#include "titan/core/Language.h"
#include "titan/core/Application.h"
#include "titan/core/Logger.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QThreadPool>

namespace titan {
namespace {
const QString kRun = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
}

QString Application::defaultDataDir() {
    const QString env = qEnvironmentVariable("TITANBOOST_DATA_DIR");
    return env.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/TitanBoost" : env;
}

Application::Application(const QString& dir, const QString& updateUrl)
    : dataDir(dir), db(dir + "/titanboost.db"), settings(dir + "/settings.ini"), backup(db), library(db),
      gaming(backup, settings, library), startup(backup), engine(backup), recorder(db), benchmark(db),
      updater(updateUrl, Updater::defaultKey(), TITAN_VERSION, dir + "/updates"),
      meter([this](bool on) { on ? gaming.boostNow() : gaming.endBoost(); }, [this] { return gaming.boosted(); }) {}

Application::~Application() {
    monitor.stop();
    fps.stop();
    recorder.finish();
    // Hintergrundaufgaben greifen auf die Dienste zu und muessen vorher enden.
    QThreadPool::globalInstance()->waitForDone();
    backup.recover();
}

bool Application::init(QString* error) {
    if (!QDir().mkpath(dataDir)) { if (error) *error = tx("Der Datenordner ist nicht beschreibbar: ") + dataDir; return false; }
    Log::init(dataDir + "/logs");
    Log::info("app", QString("TITAN BOOST %1 startet, Adminrechte: %2").arg(TITAN_VERSION, win::isElevated() ? "ja" : "nein"));
    if (!db.open(error)) return false;
    registerSystemHandlers(backup);
    recovered = backup.recover();
    if (recovered.reverted) Log::info("app", QString("%1 temporäre Änderungen aus der letzten Sitzung zurückgesetzt").arg(recovered.reverted));
    return true;
}

void Application::start() {
    connect(&monitor, &MonitorService::snapshot, this, &Application::onSnapshot);
    connect(&gaming, &GamingOptimizer::gameStarted, this, [this](const QString& name, quint32 pid, bool boosted) {
        fps.setTarget(pid);
        if (!recorder.active()) {
            m_autoRecording = true;
            recorder.start(name, boosted);
            emit recordingChanged();
        }
    });
    connect(&gaming, &GamingOptimizer::gameEnded, this, [this] {
        meter.cancel(tx("Das Spiel wurde beendet, bevor die Messung fertig war."));
        if (m_autoRecording)
            if (const qint64 id = stopRecording()) emit gameReport(id);
    });
    connect(&gaming, &GamingOptimizer::boostChanged, this, [this] { if (gaming.boosted() && recorder.active()) recorder.markBoosted(); });
    fps.start();
    monitor.start(settings.updateIntervalMs());
    gaming.start();
    updater.setAutomatic(settings.checkUpdates());
}

void Application::onSnapshot(const SystemSnapshot& s) {
    // Ziel der FPS-Messung: das erkannte Spiel, sonst das zuletzt aktive andere Programm.
    if (gaming.gameRunning()) fps.setTarget(gaming.currentPid());
    else if (!recorder.active())
        if (const quint32 pid = win::foregroundPid(); pid && pid != GetCurrentProcessId()) fps.setTarget(pid);
    const auto frames = fps.takeFrames();
    meter.add(frames, gaming.gameRunning() && win::foregroundPid() == gaming.currentPid());
    recorder.add(s, frames);
    if (const auto* g = s.mainGpu(); g && settings.tempWarning() && m_gpuTemp.add(g->tempC, settings.tempLimit(), s.timestampMs)) emit gpuHot(*g->tempC);
    emit sample(s, frames);
}

void Application::startRecording(const QString& name) {
    if (recorder.active()) return;
    m_autoRecording = false;
    recorder.start(name, gaming.boosted());
    emit recordingChanged();
}
qint64 Application::stopRecording() {
    m_autoRecording = false;
    const qint64 id = recorder.finish();
    emit recordingChanged();
    if (id) emit sessionSaved(id);
    return id;
}

bool Application::autostart() const { return win::regString(HKEY_CURRENT_USER, kRun, "TitanBoost").has_value(); }
Result Application::setAutostart(bool on) {
    const QString cmd = "\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\" --tray";
    return backup.apply({BackupManager::newSession(), tx("Einstellungen"), "registry", RegistryValueHandler::makeTarget("HKCU", kRun, "TitanBoost"),
                         QString(tx("TITAN BOOST beim Windows-Start %1")).arg(on ? tx("öffnen") : tx("nicht mehr öffnen")),
                         on ? RegistryValueHandler::string(cmd) : RegistryValueHandler::absent(), false}).result;
}
} // namespace titan
