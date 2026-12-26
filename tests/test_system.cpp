// Liest echte Werte dieses Rechners. Es wird nichts veraendert.
#include "titan/monitoring/MonitorService.h"
#include "titan/monitoring/Monitors.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/GameLibrary.h"
#include "titan/optimization/GamingOptimizer.h"
#include "titan/optimization/NetworkAnalyzer.h"
#include "titan/optimization/StartupManager.h"
#include "titan/platform/PowerManager.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QTemporaryDir>
#include <atomic>
#include <thread>
#include <QtTest>
using namespace titan;

class TestSystem : public QObject {
    Q_OBJECT
private slots:
    void liveMonitoring() {
        QList<SystemSnapshot> got;
        MonitorService m;
        connect(&m, &MonitorService::snapshot, this, [&](const SystemSnapshot& s) { got << s; });
        m.start(500);
        QTRY_VERIFY_WITH_TIMEOUT(got.size() >= 6, 15000);
        m.stop();
        const auto& s = got.last();
        QVERIFY(s.cpu.load && *s.cpu.load >= 0 && *s.cpu.load <= 100);
        QVERIFY(s.cpu.mhz && *s.cpu.mhz > 300 && *s.cpu.mhz < 8000);
        QCOMPARE(int(s.cpu.cores.size()), int(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)));
        double coreSum = 0;
        for (double c : s.cpu.cores) coreSum += c;
        qInfo() << "Mittel der Threads" << coreSum / double(s.cpu.cores.size()) << "Gesamt" << *s.cpu.load;
        QVERIFY(qAbs(coreSum / double(s.cpu.cores.size()) - *s.cpu.load) < 5);
        QVERIFY(s.ram.total > 0 && s.ram.used < s.ram.total);
        qInfo() << "CPU" << *s.cpu.load << "%" << *s.cpu.mhz << "MHz, Temp" << s.cpu.tempC.value_or(-1) << "RAM" << s.ram.load << "%";
        for (const auto& g : s.gpus)
            qInfo() << g.name << g.vendor << "Last" << g.load.value_or(-1) << "VRAM" << formatBytes(double(g.vramUsed.value_or(0))) << "/" << formatBytes(double(g.vramTotal))
                    << "Temp" << g.tempC.value_or(-1) << "Takt" << g.coreMhz.value_or(-1) << g.sensorSource;
        qInfo() << "Disk" << s.disk.active.value_or(-1) << s.disk.readBps.value_or(-1) << "Netz" << s.net.downBps;
    }
    void monitoringCost() {
        FILETIME c, e, k0, u0, k1, u1;
        const auto t = [](FILETIME f) { return double((quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
        MonitorService m;
        m.start(1000);
        QTest::qWait(3000);
        GetProcessTimes(GetCurrentProcess(), &c, &e, &k0, &u0);
        QTest::qWait(10000);
        GetProcessTimes(GetCurrentProcess(), &c, &e, &k1, &u1);
        const double pct = (t(k1) + t(u1) - t(k0) - t(u0)) / 10.0 / GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) * 100;
        qInfo() << "Monitoring kostet" << pct << "% der gesamten CPU-Leistung";
        QVERIFY(pct < 1.0);
    }
    void systemInfo() {
        const auto s = readSystemInfo();
        qInfo() << s.cpuName << s.cores << s.threads << s.windowsName << s.windowsBuild << s.mainboard << s.bios << s.disks << s.ramModules;
        QVERIFY(!s.cpuName.isEmpty() && s.threads > 0 && !s.windowsName.isEmpty());
        QVERIFY(!readVolumes().isEmpty());
        for (const auto& v : readVolumes()) qInfo() << v.root << (!v.rotational ? "unbekannt" : *v.rotational ? "HDD" : "SSD");
    }
    void processes() {
        win::ProcessSampler p;
        p.sample();
        p.sample();   // Metadaten sind jetzt zwischengespeichert
        std::atomic_bool stop{false};
        std::thread busy1([&] { while (!stop) {} }), busy2([&] { while (!stop) {} });
        QTest::qSleep(1500);
        const auto l = p.sample();
        stop = true;
        busy1.join();
        busy2.join();
        const double expected = 200.0 / GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        const auto self = std::find_if(l.begin(), l.end(), [](const auto& x) { return x.pid == GetCurrentProcessId(); });
        QVERIFY(self != l.end());
        QVERIFY(self->isProtected);
        qInfo() << "zwei volle Threads:" << self->cpuPercent << "% statt" << expected << "%";
        QVERIFY(self->cpuPercent > expected * 0.75 && self->cpuPercent < expected * 1.15);
        for (const auto& x : l) if (x.name == "lsass.exe" || x.name == "explorer.exe") QVERIFY(x.isProtected);
    }
    void powerAndGameMode() {
        const auto plans = win::powerPlans();
        QVERIFY(std::any_of(plans.begin(), plans.end(), [](const auto& p) { return p.active; }));
        for (const auto& p : plans) qInfo() << p.guid << p.name << p.active;
        qInfo() << "Spielmodus" << readGameMode().enabled;
    }
    void startupAndGames() {
        QTemporaryDir d;
        Database db(d.path() + "/t.db");
        QVERIFY(db.open());
        BackupManager b(db);
        for (const auto& i : StartupManager(b).items()) {
            QVERIFY(!i.name.isEmpty() && !i.changeTarget.isEmpty());
            qInfo().noquote() << i.source << i.name << (i.enabled ? "an" : "aus") << i.publisher << i.path;
        }
        GameLibrary g(db);
        const auto running = win::ProcessSampler().sample();
        for (const auto& x : g.detect()) {
            const auto proc = GameLibrary::findProcess(x, running);
            qInfo().noquote() << "Spiel" << x.launcher << x.name << x.directory << (proc ? "laeuft: " + proc->name : QString());
        }
        QVERIFY(!g.addManual("x", "C:/gibtsnicht.exe"));
        QVERIFY(!g.addManual("x", win::windowsDir() + "/notepad.exe"));
        QVERIFY(g.addManual("", QCoreApplication::applicationFilePath()));
        QVERIFY(!g.addManual("", QCoreApplication::applicationFilePath()));
        const auto l = g.detect();
        const auto m = std::find_if(l.begin(), l.end(), [](const auto& x) { return x.launcher == "Manuell"; });
        QVERIFY(m != l.end() && m->name == "test_system");
        const auto p = GameLibrary::findProcess(*m, win::ProcessSampler().sample());
        QVERIFY(p && p->pid == GetCurrentProcessId());
    }
    void network() {
        std::atomic_bool cancel{false};
        const auto a = NetworkAnalyzer::adapters();
        for (const auto& i : a) qInfo().noquote() << i.name << i.type << i.linkBps / 1000000 << "Mbit/s" << (i.dns.isEmpty() ? "ohne DNS" : "mit DNS");
        const auto p = NetworkAnalyzer::ping("127.0.0.1", 3, cancel);
        QCOMPARE(p.received, 3);
        QCOMPARE(p.loss(), 0.0);
        QVERIFY(!NetworkAnalyzer::ping("gibt.es.nicht.invalid", 1, cancel).error.isEmpty());
    }
};
QTEST_GUILESS_MAIN(TestSystem)
#include "test_system.moc"
