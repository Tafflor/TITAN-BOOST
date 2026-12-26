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
        app.settings.setBackgroundPrograms({"titantestbg.exe"});
        // Laeuft ein echtes Spiel, wuerde der Test dessen Prozess anfassen.
        const auto running = win::ProcessSampler().sample();
        for (const auto& x : app.library.detect())
            if (GameLibrary::findProcess(x, running)) QSKIP(qPrintable(x.name + " laeuft gerade."));
        QVERIFY(app.library.addManual("Testspiel", game));
        QSignalSpy started(&app.gaming, &GamingOptimizer::gameStarted), ended(&app.gaming, &GamingOptimizer::gameEnded), saved(&app, &Application::sessionSaved);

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
        const auto s = app.recorder.load(saved[0][0].toLongLong());
        QVERIFY(s && s->boosted && s->game == "Testspiel" && s->series.size() >= 10);
        QVERIFY(s->avgCpu && !s->frames);   // ping zeichnet nichts, also gibt es keine erfundenen FPS
    }
};
QTEST_GUILESS_MAIN(TestGaming)
#include "test_gaming.moc"
