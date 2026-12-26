#include "titan/core/Language.h"
#include "titan/optimization/OptimizationEngine.h"
#include "titan/monitoring/Monitors.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/DiskCleaner.h"
#include "titan/optimization/GamingOptimizer.h"
#include "titan/optimization/StartupManager.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/PowerManager.h"
#include "titan/platform/ProcessService.h"
#include <QThread>

namespace titan {
BoostReport OptimizationEngine::analyze(const std::function<void(int, QString)>& progress) {
    BoostReport rep;
    auto& f = rep.findings;
    const QString session = BackupManager::newSession();

    progress(5, tx("Hintergrundprozesse messen"));
    win::ProcessSampler sampler;
    sampler.sample();
    QThread::msleep(2000);
    auto procs = sampler.sample();
    const quint32 foreground = win::foregroundPid();
    rep.processes = int(procs.size());
    std::sort(procs.begin(), procs.end(), [](const auto& a, const auto& b) { return a.cpuPercent > b.cpuPercent; });
    int busy = 0;
    for (const auto& p : procs) {
        if (p.isProtected || p.pid == foreground) continue;
        ++rep.background;
        if (p.cpuPercent < 3.0 || busy >= 5) continue;
        ++busy;
        const QString label = p.description.isEmpty() ? p.name : p.description;
        Finding x;
        x.title = QString(tx("%1 belastet die CPU mit %2 %")).arg(label).arg(formatNumber(p.cpuPercent, 1));
        x.detail = tx("Die Priorität lässt sich senken, bis das Programm endet. Es läuft weiter und gibt anderen Programmen Vorrang.");
        x.severity = Finding::Suggestion;
        x.change = ChangeRequest{session, "Boost", "priority", ProcessPriorityHandler::makeTarget(p.pid, p.created, p.name),
                                 tx("Priorität von ") + p.name + tx(" gesenkt"), ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal), true};
        f << x;
    }
    if (!busy) f << Finding{tx("Keine auffällige Hintergrundlast"), QString(tx("%1 Prozesse geprüft, keiner liegt dauerhaft über 3 % CPU.")).arg(rep.processes), Finding::Good, {}, false, "cpu"};

    progress(35, tx("Arbeitsspeicher prüfen"));
    const RamSample ram = RamMonitor().read();
    if (ram.load >= 85) {
        std::sort(procs.begin(), procs.end(), [](const auto& a, const auto& b) { return a.workingSet > b.workingSet; });
        QStringList top;
        for (const auto& p : procs) if (!p.isProtected && top.size() < 3) top << p.name + " (" + formatBytes(double(p.workingSet)) + ")";
        f << Finding{QString(tx("Arbeitsspeicher zu %1 % belegt")).arg(formatNumber(ram.load, 0)), tx("Größte Programme: ") + top.join(", ") + tx(". Nicht benötigte Programme schließen hilft."), Finding::Warning, {}, false, "ram"};
    } else {
        f << Finding{QString(tx("Arbeitsspeicher ausreichend, %1 frei")).arg(formatBytes(double(ram.available))), tx("Eine künstliche Bereinigung würde das System nur bremsen."), Finding::Good, {}, false, "ram"};
    }

    progress(45, tx("Temporäre Dateien suchen"));
    std::atomic_bool cancel{false};
    QList<CleanCategory> temp;
    for (const auto& c : DiskCleaner::defaultCategories()) if (c.recommended) temp << c;
    for (const auto& c : DiskCleaner::scan(temp, cancel)) rep.tempBytes += c.bytes;
    f << Finding{formatBytes(double(rep.tempBytes)) + tx(" temporäre Dateien gefunden"),
                 tx("Gelöschte Dateien sind nicht wiederherstellbar. Deshalb löscht der Boost nichts, du entscheidest im Datenträgerreiniger."),
                 rep.tempBytes > 500ull * 1024 * 1024 ? Finding::Suggestion : Finding::Info, {}, false, "cleaner"};
    for (const auto& v : readVolumes())
        if (v.total && double(v.free) / double(v.total) < 0.10)
            f << Finding{QString(tx("Laufwerk %1 ist fast voll")).arg(v.root.left(2)), formatBytes(double(v.free)) + tx(" von ") + formatBytes(double(v.total)) + tx(" frei. Unter 10 % werden SSDs und Windows-Updates langsamer."), Finding::Warning, {}, false, "storage"};

    progress(70, tx("Autostart analysieren"));
    int enabled = 0;
    for (const auto& i : StartupManager(m_backup).items()) {
        ++rep.startupItems;
        enabled += i.enabled;
    }
    f << Finding{QString(tx("%1 von %2 Autostart-Einträgen aktiv")).arg(enabled).arg(rep.startupItems),
                 tx("Welche Programme du beim Start brauchst, weißt nur du. Schalte sie im Autostart-Manager einzeln ab."),
                 enabled > 8 ? Finding::Suggestion : Finding::Info, {}, false, "startup"};

    progress(85, tx("Energieprofil und Spielmodus prüfen"));
    const auto plans = win::powerPlans();
    const auto active = std::find_if(plans.begin(), plans.end(), [](const auto& p) { return p.active; });
    const bool hasBalanced = std::any_of(plans.begin(), plans.end(), [](const auto& p) { return p.guid == win::kBalanced; });
    if (active != plans.end() && active->guid == win::kPowerSaver && hasBalanced && !win::onBattery())
        f << Finding{tx("Der Energiesparmodus bremst den Prozessor"), tx("Empfehlung: Wechsel zum Profil „Ausbalanciert“."), Finding::Suggestion,
                     ChangeRequest{session, "Boost", "powerplan", "active", tx("Energieprofil auf „Ausbalanciert“ gestellt"), PowerPlanHandler::plan(win::kBalanced), false}, true, "windows"};
    else if (active != plans.end())
        f << Finding{tx("Energieprofil: ") + active->name, tx("Für Spiele kann der Gaming Booster ein eigenes Profil setzen und danach zurückstellen."), Finding::Good, {}, false, "gaming"};
    if (readGameMode().enabled)
        f << Finding{tx("Windows-Spielmodus ist an"), tx("Windows gibt Spielen damit bereits Vorrang."), Finding::Good, {}, false, "windows"};
    else {
        auto rq = gameModeRequest(true, session);
        rq.module = "Boost";
        f << Finding{tx("Windows-Spielmodus ist aus"), tx("Er gibt Spielen Vorrang und unterdrückt Treiberinstallationen während des Spielens."), Finding::Suggestion, rq, true, "windows"};
    }
    std::stable_sort(f.begin(), f.end(), [](const Finding& a, const Finding& b) { return a.severity > b.severity; });
    progress(100, tx("Analyse abgeschlossen"));
    return rep;
}

OptimizationEngine::Outcome OptimizationEngine::apply(const QList<ChangeRequest>& changes) {
    Outcome o{BackupManager::newSession(), 0, {}};
    for (auto c : changes) {
        c.session = o.session;
        const auto r = m_backup.apply(c);
        if (r && r.value) { ++o.applied; o.lines << "✓ " + c.description; }
        else if (r) o.lines << "• " + c.description + tx(" (war schon so)");
        else o.lines << "✗ " + c.description + ": " + r.result.message;
    }
    return o;
}
} // namespace titan
