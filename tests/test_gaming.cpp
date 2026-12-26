// Ende-zu-Ende: ein Testprozess spielt das Spiel, ein zweiter das Hintergrundprogramm.
#include "titan/core/Application.h"
#include "titan/core/Logger.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

class TestGaming : public QObject {
    Q_OBJECT
    static DWORD priority(const QProcess& p) {
        const auto h = win::makeHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(p.processId())));
        return GetPriorityClass(h.get());
    }
private slots:
    void manualBoost() {
        QTemporaryDir d;
        const auto closeLog = qScopeGuard([] { Log::shutdown(); });
        const QString game = d.path() + "/titantestgame2.exe";
        QVERIFY(QFile::copy(win::windowsDir() + "/System32/PING.EXE", game));
        Application app(d.path() + "/data", QString());
        QString err;
        QVERIFY2(app.init(&err), qPrintable(err));
        QVERIFY(!app.settings.autoGameBoost() && !app.gaming.configured());   // Werkseinstellung
        app.gaming.useRecommended();
        QVERIFY(app.gaming.configured() && app.settings.raiseGamePriority());
        QVERIFY(app.settings.autoBackground());
        app.settings.setAutoBackground(false);
        app.settings.setGamingPowerPlan("");   // der Test laesst das Energieprofil des PCs in Ruhe
        const auto running = win::ProcessSampler().sample();
        bool antiCheat = false;
        for (const auto& p : running) antiCheat |= win::isAntiCheat(p.name);
        for (const auto& x : app.library.detect())
            if (GameLibrary::findProcess(x, running)) QSKIP(qPrintable(x.name + " laeuft gerade."));
        QVERIFY(app.library.addManual("Testspiel 2", game));
        QSignalSpy started(&app.gaming, &GamingOptimizer::gameStarted), ended(&app.gaming, &GamingOptimizer::gameEnded);
        QProcess g;
        const auto stop = qScopeGuard([&] { g.kill(); g.waitForFinished(); });
        app.gaming.start();
        g.start(game, {"-n", "60", "127.0.0.1"});
        QVERIFY(g.waitForStarted());
        const DWORD normal = priority(g);
        QTRY_COMPARE_WITH_TIMEOUT(started.count(), 1, 12000);
        QVERIFY(!started[0][2].toBool() && !app.gaming.boosted());   // ohne Zustimmung kein Boost
        app.gaming.boostNow();
        QTRY_VERIFY_WITH_TIMEOUT(app.gaming.boosted(), 5000);
        QCOMPARE(priority(g), antiCheat ? normal : DWORD(ABOVE_NORMAL_PRIORITY_CLASS));
        app.gaming.endBoost();
        QCOMPARE(priority(g), normal);
        const QString id = app.gaming.currentGame().id;
        app.settings.setGameEnabled(id, false);
        app.gaming.enableAutomatic();
        QVERIFY(app.settings.autoGameBoost() && app.settings.gameEnabled(id));
        g.kill();
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 12000);
        QVERIFY(app.backup.active().isEmpty());
    }
    void boostLifecycle() {
        QTemporaryDir d;
        const auto closeLog = qScopeGuard([] { Log::shutdown(); });   // sonst bleibt der Ordner gesperrt
        const QString game = d.path() + "/titantestgame.exe", back = d.path() + "/titantestbg.exe";
        QVERIFY(QFile::copy(win::windowsDir() + "/System32/PING.EXE", game));
        QVERIFY(QFile::copy(win::windowsDir() + "/System32/PING.EXE", back));
        bool antiCheat = false;
        for (const auto& p : win::ProcessSampler().sample()) antiCheat |= win::isAntiCheat(p.name);

        Application app(d.path() + "/data");
        QString err;
        QVERIFY2(app.init(&err), qPrintable(err));
        app.settings.setAutoGameBoost(true);
        app.settings.setRaiseGamePriority(true);
        app.settings.setAutoBackground(false);   // fremde Programme bleiben im Test unberuehrt
        app.settings.setBackgroundPrograms({"titantestbg.exe"});
        // Laeuft ein echtes Spiel, wuerde der Test dessen Prozess anfassen.
        const auto running = win::ProcessSampler().sample();
        for (const auto& x : app.library.detect())
            if (GameLibrary::findProcess(x, running)) QSKIP(qPrintable(x.name + " laeuft gerade."));
        QVERIFY(app.library.addManual("Testspiel", game));
        QSignalSpy started(&app.gaming, &GamingOptimizer::gameStarted), ended(&app.gaming, &GamingOptimizer::gameEnded), saved(&app, &Application::sessionSaved), report(&app, &Application::gameReport);

        QProcess g, b;
        const auto stop = qScopeGuard([&] { g.kill(); b.kill(); g.waitForFinished(); b.waitForFinished(); });
        b.start(back, {"-n", "60", "127.0.0.1"});
        QVERIFY(b.waitForStarted());
        const DWORD normal = priority(b);
        app.start();
        g.start(game, {"-n", "60", "127.0.0.1"});
        QVERIFY(g.waitForStarted());

        QTRY_COMPARE_WITH_TIMEOUT(started.count(), 1, 12000);
        QTRY_VERIFY_WITH_TIMEOUT(app.gaming.boosted(), 5000);
        QCOMPARE(app.gaming.currentPid(), quint32(g.processId()));
        QCOMPARE(priority(b), DWORD(BELOW_NORMAL_PRIORITY_CLASS));
        QCOMPARE(priority(g), antiCheat ? normal : DWORD(ABOVE_NORMAL_PRIORITY_CLASS));
        QVERIFY(app.recorder.active());
        QTest::qWait(11000);

        g.kill();
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 12000);
        QVERIFY(!app.gaming.boosted());
        QCOMPARE(priority(b), normal);
        QVERIFY(app.backup.active().isEmpty());
        QCOMPARE(saved.count(), 1);
        QVERIFY(report.count() == 1 && report[0][0] == saved[0][0]);
        const auto s = app.recorder.load(saved[0][0].toLongLong());
        QVERIFY(s && s->boosted && s->game == "Testspiel" && s->series.size() >= 10);
        QVERIFY(s->avgCpu && !s->frames);   // ping zeichnet nichts, also gibt es keine erfundenen FPS
    }
};
QTEST_GUILESS_MAIN(TestGaming)
#include "test_gaming.moc"
