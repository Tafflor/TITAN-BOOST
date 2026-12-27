#include "titan/core/Language.h"
#include "titan/optimization/GamingOptimizer.h"
#include "titan/core/Async.h"
#include <QDir>
#include <QSet>
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/PowerManager.h"
#include "titan/platform/WinUtil.h"

namespace titan {
static const QString kGameBar = "Software\\Microsoft\\GameBar";

GameModeInfo readGameMode() {
    // Ohne Eintrag ist der Spielmodus in Windows standardmaessig an.
    return {win::regDword(HKEY_CURRENT_USER, kGameBar, "AutoGameModeEnabled").value_or(1) != 0};
}
ChangeRequest gameModeRequest(bool on, const QString& session) {
    return {session, "Windows", "registry", RegistryValueHandler::makeTarget("HKCU", kGameBar, "AutoGameModeEnabled"),
            QString(tx("Windows-Spielmodus %1")).arg(on ? tx("eingeschaltet") : tx("ausgeschaltet")), RegistryValueHandler::dword(on ? 1 : 0), false};
}

QList<win::ProcessInfo> busyBackground(QList<win::ProcessInfo> all, const win::ProcessInfo& game, const QString& gameDir) {
    static const QSet<QString> keep{"discord.exe", "discordptb.exe", "discordcanary.exe", "ts3client_win64.exe", "teamspeak.exe", "mumble.exe", "obs64.exe", "obs32.exe",
        "streamlabs obs.exe", "streamlabs desktop.exe", "medal.exe", "medalencoder.exe", "nvcontainer.exe", "nvidia share.exe", "nvidia overlay.exe", "nvidia broadcast.exe",
        "nvidia broadcast ui.exe", "radeonsoftware.exe", "voicemeeter.exe", "voicemeeterpro.exe", "voicemeeter8x64.exe", "steelseriessonar.exe", "wavelink.exe", "titanboost.exe"};
    const QString dir = gameDir.isEmpty() ? QString() : QDir::cleanPath(QDir::fromNativeSeparators(gameDir)).toLower() + "/";
    all.removeIf([&](const win::ProcessInfo& p) {
        const QString n = p.name.toLower();
        return p.isProtected || win::hasOwnAntiCheat(p.name) || p.cpuPercent < 1.0 || p.pid == game.pid || p.pid == GetCurrentProcessId() || p.parentPid == game.pid || n == game.name.toLower() || keep.contains(n)
            || (!dir.isEmpty() && QDir::fromNativeSeparators(p.path).toLower().startsWith(dir));
    });
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.cpuPercent > b.cpuPercent; });
    return all.mid(0, 8);
}

GamingOptimizer::GamingOptimizer(BackupManager& b, SettingsManager& s, GameLibrary& l, QObject* parent)
    : QObject(parent), m_backup(b), m_settings(s), m_library(l) {
    m_timer.setInterval(4000);
    connect(&m_timer, &QTimer::timeout, this, &GamingOptimizer::scan);
}
GamingOptimizer::~GamingOptimizer() {
    if (!m_session.isEmpty()) m_backup.revertSession(m_session);
}

void GamingOptimizer::start() { refreshLibrary(); m_timer.start(); }

void GamingOptimizer::refreshLibrary() {
    runAsync(this, [lib = &m_library] { return lib->detect(); }, [this](const QList<Game>& g) {
        m_games = g;
        emit libraryChanged();
    });
}

void GamingOptimizer::scan() {
    if (m_scanning || m_games.isEmpty()) return;
    m_scanning = true;
    runAsync(this, [games = m_games, sampler = m_sampler, cur = m_running ? m_game.id : QString()] {
        const auto procs = sampler->sample();
        Found f;
        for (const auto& g : games) {
            const auto p = GameLibrary::findProcess(g, procs);
            if (!p) continue;
            if (!f.valid || g.id == cur) f = {true, g, *p};
        }
        return f;
    }, [this](const Found& f) { m_scanning = false; onScan(f); });
}

void GamingOptimizer::onScan(const Found& f) {
    if (m_running && (!f.valid || f.game.id != m_game.id)) {
        const QString name = m_game.name;
        m_running = false;
        m_process = {};
        endBoost();
        emit gameEnded(name);
    }
    if (f.valid && !m_running) {
        m_running = true;
        m_game = f.game;
        m_process = f.process;
        const bool boost = m_settings.autoGameBoost() && m_settings.gameEnabled(m_game.id);
        if (boost) boostNow();
        emit gameStarted(m_game.name, m_process.pid, boost);
    } else if (f.valid && f.process.pid != m_process.pid) {
        m_process = f.process;   // z. B. Launcher wurde durch das eigentliche Spiel ersetzt
        emit boostChanged();
    }
}

bool GamingOptimizer::configured() const {
    return !m_settings.gamingPowerPlan().isEmpty() || m_settings.raiseGamePriority() || m_settings.autoBackground() || !m_settings.backgroundPrograms().isEmpty();
}
void GamingOptimizer::useRecommended() {
    for (const auto& p : win::powerPlans())
        if (!p.guid.compare(win::kHighPerformance, Qt::CaseInsensitive)) m_settings.setGamingPowerPlan(p.guid);
    m_settings.setRaiseGamePriority(true);
    m_settings.setAutoBackground(true);
    emit boostChanged();
}
void GamingOptimizer::enableAutomatic() {
    m_settings.setAutoGameBoost(true);
    if (m_running) m_settings.setGameEnabled(m_game.id, true);
    emit libraryChanged();
    emit boostChanged();
}

void GamingOptimizer::boostNow() {
    if (!m_running || boosted() || m_boosting) return;
    m_boosting = true;
    struct Outcome { QString session; QStringList log; };
    const QString session = BackupManager::newSession();
    runAsync(this, [session, game = m_process, plan = m_settings.gamingPowerPlan(), raise = m_settings.raiseGamePriority(),
                    names = m_settings.backgroundPrograms(), dir = m_game.directory, busy = m_settings.autoBackground(), backup = &m_backup, sampler = m_sampler]() -> Outcome {
        Outcome o{session, {}};
        const auto apply = [&](const QString& kind, const QString& target, const QString& text, const QJsonObject& value) {
            const auto r = backup->apply({session, "Gaming", kind, target, text, value, true});
            if (r && r.value) o.log << "✓ " + text;
            else if (r) o.log << "• " + text + tx(" (war schon so)");
            else o.log << "✗ " + text + ": " + r.result.message;
        };
        if (!plan.isEmpty()) {
            QString name;
            for (const auto& p : win::powerPlans()) if (p.guid == plan) name = p.name;
            if (name.isEmpty()) o.log << tx("✗ Das gewählte Energieprofil gibt es nicht mehr");
            else if (win::onBattery()) o.log << tx("• Energieprofil bleibt im Akkubetrieb unverändert");
            else apply("powerplan", "active", tx("Energieprofil „") + name + tx("“ für die Spielzeit"), PowerPlanHandler::plan(plan));
        }
        const auto procs = sampler->sample();
        bool antiCheat = win::hasOwnAntiCheat(game.name);
        for (const auto& p : procs) antiCheat |= win::isAntiCheat(p.name);
        if (raise) {
            if (antiCheat) o.log << tx("• Spielpriorität bleibt unverändert, weil ein Anti-Cheat aktiv ist");
            else apply("priority", ProcessPriorityHandler::makeTarget(game.pid, game.created, game.name),
                       tx("Priorität von ") + game.name + tx(" leicht erhöht"), ProcessPriorityHandler::level(ProcessPriorityHandler::AboveNormal));
        }
        if (busy)
            for (const auto& p : busyBackground(procs, game, dir))
                if (!names.contains(p.name.toLower()))
                    apply("priority", ProcessPriorityHandler::makeTarget(p.pid, p.created, p.name),
                          QString(tx("%1 zurückgestellt (%2 % CPU)")).arg(p.name).arg(p.cpuPercent, 0, 'f', 1), ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal));
        for (const auto& p : procs)
            if (!p.isProtected && !win::hasOwnAntiCheat(p.name) && p.pid != game.pid && names.contains(p.name.toLower()))
                apply("priority", ProcessPriorityHandler::makeTarget(p.pid, p.created, p.name),
                      tx("Priorität von ") + p.name + tx(" gesenkt"), ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal));
        if (o.log.isEmpty()) o.log << tx("Es ist keine Optimierung ausgewählt");
        return o;
    }, [this](const Outcome& o) {
        m_boosting = false;
        m_log = o.log;
        m_session = o.session;
        if (!m_running) endBoost();   // Spiel wurde waehrenddessen beendet
        emit boostChanged();
    });
}

void GamingOptimizer::endBoost() {
    if (m_session.isEmpty()) return;
    const auto s = m_backup.revertSession(m_session);
    m_session.clear();
    m_log = s.problems.isEmpty() ? QStringList{tx("Alle temporären Optimierungen wurden zurückgesetzt")} : s.problems;
    emit boostChanged();
}
} // namespace titan
