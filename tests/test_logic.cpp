#include "titan/benchmark/BenchmarkEngine.h"
#include "titan/benchmark/PerformanceAnalyzer.h"
#include "titan/core/Changelog.h"
#include "titan/monitoring/Monitors.h"
#include "titan/monitoring/TempGuard.h"
#include "titan/optimization/FpsAdvisor.h"
#include "titan/optimization/GamingOptimizer.h"
#include "titan/optimization/GameLibrary.h"
#include "titan/optimization/NetworkAnalyzer.h"
#include "titan/optimization/StartupManager.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

class TestLogic : public QObject {
    Q_OBJECT
private slots:
    void stutters() {
        std::vector<float> f(2000, 5.f);
        QCOMPARE(countStutters(f), 0ull);
        f[500] = 40.f; f[501] = 40.f; f[1500] = 60.f;
        f[1000] = 3000.f;   // Ladezeit
        f[1200] = 9.f;      // kaum spuerbar
        QCOMPARE(countStutters(f), 3ull);
        std::fill(f.begin() + 1600, f.end(), 16.f);   // Wechsel auf 60 FPS ist kein Dauerruckeln
        QCOMPARE(countStutters(f), 6ull);
        QCOMPARE(countStutters({}), 0ull);
    }
    void tempWarning() {
        TempGuard g;
        int n = 0;
        const auto hold = [&](qint64 from, qint64 to, std::optional<double> t) { for (qint64 s = from; s < to; ++s) n += g.add(t, 85, s * 1000); };
        hold(0, 9, 90);    QCOMPARE(n, 0);
        hold(9, 10, 80);   hold(10, 19, 90); QCOMPARE(n, 0);   // nur kurze Spitzen
        hold(19, 400, 90); QCOMPARE(n, 1);
        hold(400, 420, 83); hold(420, 2000, 88); QCOMPARE(n, 1);   // nicht genug abgekuehlt
        hold(2000, 2010, 70); hold(2010, 2100, 88); QCOMPARE(n, 2);
        hold(2100, 2110, 70); hold(2110, 2200, 88); QCOMPARE(n, 2);   // hoechstens alle 10 Minuten
        hold(9000, 9100, std::nullopt); QCOMPARE(n, 2);
    }
    void previousSession() {
        QTemporaryDir d;
        Database db(d.path() + "/t.db");
        QVERIFY(db.open(nullptr));
        const auto add = [&](const QString& game, const QString& stats) { qint64 id = 0; db.exec("INSERT INTO game_sessions(game,started,ended,boosted,stats,series) VALUES(?,?,?,?,?,?)", {game, 0, 600000, 0, stats, "[]"}, &id); return id; };
        SessionRecorder r(db);
        const auto a = add("A", R"({"avgFps":100,"stutters":7})");
        add("B", R"({"avgFps":50})");
        add("A", "{}");   // ohne FPS nicht vergleichbar
        const auto now = r.load(add("A", R"({"avgFps":120})"));
        QVERIFY(now && !now->stutters);
        const auto p = r.previous(*now);
        QVERIFY(p && p->id == a && p->stutters == 7ull);
        QVERIFY(!r.previous(*p));
    }
    void ramSpeedFromPartNumber() {
        const QList<std::pair<const char*, int>> parts{{"F4-3200C16-16GTZR", 3200}, {"CMK16GX4M2B3200C16", 3200}, {"F5-6000J3038F16G", 6000}, {"CMK32GX5M2B5600C36  ", 5600},
            {"F4-3600C18D-32GVK", 3600}, {"M378A1K43CB2-CTD", 0}, {"", 0}, {"1234", 0}, {"KF432C16BB/8", 0}};
        for (const auto& [p, v] : parts) QCOMPARE(fpsadvice::ratedRamSpeed(p).value_or(0), v);
        const auto brakes = [](const fpsadvice::Hardware& h) { int n = 0; for (const auto& i : fpsadvice::fromHardware(h)) n += i.brake; return n; };
        QCOMPARE(brakes({{"F4-3200C16-16GTZR", "F4-3200C16-16GTZR"}, 2133, 239, 239, false}), 1);
        QCOMPARE(brakes({{"F4-3200C16-16GTZR"}, 3200, 239, 240, false}), 0);
        QCOMPARE(brakes({{"F4-3200C16-16GTZR", "unbekannt"}, 2133, 60, 144, true}), 2);   // unbekannter Riegel: keine Behauptung
        QCOMPARE(brakes({}), 0);
    }
    void gameLimit() {
        using fpsadvice::fromGame;
        QVERIFY(fromGame(90, 99, 40, 144)->title.contains("Grafikkarte"));
        QVERIFY(fromGame(251, 27, 50, 239)->title.contains("250"));
        QVERIFY(fromGame(143.6, 50, 20, 144)->title.contains("144"));
        QVERIFY(fromGame(200, 50, 60, 144)->title.contains("Prozessor"));
        QVERIFY(!fromGame(0, 50, 50, 144) && !fromGame(200, {}, 50, 144));
    }
    void busyBackgroundIsCareful() {
        const auto p = [](quint32 pid, const char* n, double cpu, const char* path = "C:/x/a.exe", bool prot = false, quint32 parent = 0) {
            win::ProcessInfo i; i.pid = pid; i.name = n; i.cpuPercent = cpu; i.path = path; i.isProtected = prot; i.parentPid = parent; return i; };
        const auto game = p(1, "spiel.exe", 40, "D:/Spiel/bin/spiel.exe");
        QList<win::ProcessInfo> all{game, p(2, "chrome.exe", 5), p(3, "Discord.exe", 6), p(4, "vgc.exe", 9, "C:/x", true), p(5, "ruhig.exe", 0.4),
                                    p(6, "helfer.exe", 7, "D:\\Spiel\\helfer.exe"), p(7, "kind.exe", 7, "C:/k.exe", false, 1), p(8, "updater.exe", 8)};
        const auto r = busyBackground(all, game, "D:/Spiel");
        QCOMPARE(r.size(), 2);
        QCOMPARE(r[0].name, QString("updater.exe"));
        QCOMPARE(r[1].name, QString("chrome.exe"));
        for (quint32 i = 20; i < 40; ++i) all << p(i, "viel.exe", 3);
        QCOMPARE(busyBackground(all, game, "").size(), 8);
    }
    void boostMeterIsHonest() {
        bool boosted = true;
        BoostMeter m([&](bool on) { boosted = on; }, [&] { return boosted; });
        const auto run = [&](float off, float on) {
            m.start();
            m.add(std::vector<float>(1000, 1.f), false);   // Hintergrund zaehlt nicht
            if (m.percentDone() != 0) return;
            for (int i = 0; i < 100000 && m.state() == BoostMeter::Running; ++i) { const float t = boosted ? on : off; m.add(std::vector<float>(size_t(1000 / t), t), true); }
        };
        run(5.f, 4.f);
        QCOMPARE(m.state(), BoostMeter::Done);
        QVERIFY(m.result().clear && qAbs(m.result().off.avgFps - 200) < 0.5 && qAbs(m.result().on.avgFps - 250) < 0.5);
        QVERIFY(boosted);   // Ausgangszustand wieder da
        run(5.f, 4.97f);
        QVERIFY(!m.result().clear && m.result().same && m.text().contains("kaum einen Unterschied"));
        // Wie bei Simon: mal schneller, mal langsamer. Dann darf keine FPS-Differenz erscheinen.
        const auto phases = [&](auto frameMs) {
            m.start();
            for (int i = 0; i < 100000 && m.state() == BoostMeter::Running; ++i) { const float t = frameMs(m.percentDone() * BoostMeter::kPhases / 100, boosted); m.add(std::vector<float>(size_t(1000 / t), t), true); }
        };
        phases([](int phase, bool on) { return !on ? 5.f : phase / 2 % 2 ? 4.f : 8.f; });
        QVERIFY(m.state() == BoostMeter::Done && !m.result().clear && !m.result().same);
        QVERIFY(m.text().contains("Kein eindeutiges Ergebnis") && !m.text().contains("%") && !m.text().contains(QChar(0x2212)));
        // Das Spiel wird stetig langsamer, der Boost bewirkt nichts.
        phases([](int phase, bool) { return 5.f + 0.2f * float(phase); });
        QVERIFY(m.state() == BoostMeter::Done && !m.result().clear);
        // Ruckler direkt nach jedem Wechsel ins Spiel zaehlen nicht.
        m.start();
        m.add(std::vector<float>(90, 100.f), true);
        QCOMPARE(m.percentDone(), 0);
        m.add({}, false);
        m.add(std::vector<float>(90, 100.f), true);
        QCOMPARE(m.percentDone(), 0);
        for (int i = 0; i < 1000 && m.state() == BoostMeter::Running; ++i) m.add(std::vector<float>(200, 5.f), true);
        QVERIFY(m.state() == BoostMeter::Done && m.result().off.low1 > 150);
        run(4.f, 5.f);
        QVERIFY(m.result().clear && m.result().percent < 0 && m.text().contains("bremst"));
        boosted = false;
        m.start();
        m.cancel("x");
        QVERIFY(m.state() == BoostMeter::Aborted && !boosted && m.text() == "x");
    }
    static QString text(const QString& path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).remove('\r') : QString(); }
    // Jeder Text der Oberflaeche braucht eine englische Fassung mit denselben Platzhaltern.
    void translationIsComplete() {
        const QString root = QFINDTESTDATA("../resources/en.txt").chopped(16);
        QHash<QString, QString> table;
        for (const auto& l : text(root + "resources/en.txt").split('\n', Qt::SkipEmptyParts)) {
            const QString de = l.section('|', 0, 0), en = l.section('|', 1);
            QVERIFY2(!en.isEmpty() && !table.contains(de), qPrintable(l));
            for (int i = 1; i < 10; ++i) QVERIFY2(de.contains("%" + QString::number(i)) == en.contains("%" + QString::number(i)), qPrintable(l));
            table[de] = en;
        }
        static const QRegularExpression call("\\btx\\(((?:\\s*\\x22(?:[^\\x22\\\\]|\\\\.)*\\x22)+)\\)"), part("\\x22((?:[^\\x22\\\\]|\\\\.)*)\\x22");
        int n = 0;
        for (const auto* dir : {"src", "include"})
            for (QDirIterator it(root + dir, {"*.cpp", "*.h"}, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
                const QString code = text(it.next());
                QVERIFY(!code.contains("tx(\"Sicherheitssoftware"));   // Schutzpruefungen vergleichen diesen Text, er darf nicht von der Sprache abhaengen
                for (const auto& m : call.globalMatch(code)) {
                    QString key;
                    for (const auto& p : part.globalMatch(m.captured(1))) key += p.captured(1);
                    key.replace("\\u00a0", QChar(0xa0)).replace("\\\"", "\"");
                    QVERIFY2(table.contains(key), qPrintable(it.fileName() + ": " + key));
                    ++n;
                }
            }
        QVERIFY(n > 600);
    }
    void changelogIsComplete() {
        const auto all = parseChangelog(text(QFINDTESTDATA("../resources/changelog.txt"))), en = parseChangelog(text(QFINDTESTDATA("../resources/changelog_en.txt")));
        QCOMPARE(en.size(), all.size());
        for (qsizetype i = 0; i < all.size(); ++i) QVERIFY2(en[i].version == all[i].version && en[i].items.size() == all[i].items.size(), qPrintable(all[i].version));
        QVERIFY(!all.isEmpty());
        QCOMPARE(all[0].version, QString(TITAN_VERSION));   // jede Version braucht ihre Neuheiten
        for (qsizetype i = 0; i < all.size(); ++i) {
            QVERIFY2(!all[i].items.isEmpty(), qPrintable(all[i].version));
            if (i) QVERIFY(isNewSince(all[i - 1].version, all[i].version, TITAN_VERSION));
        }
        QVERIFY(isNewSince("1.10.0", "1.9.0", "1.10.0") && !isNewSince("1.9.0", "1.9.0", "1.10.0"));
        QVERIFY(isNewSince("1.10.0", "", "1.10.0") && !isNewSince("1.9.0", "", "1.10.0"));
    }
    void frameStats() {
        std::vector<float> f(990, 10.f);
        f.insert(f.end(), 10, 50.f);
        const auto s = computeFrameStats(f);
        QCOMPARE(s.frames, 1000ull);
        QVERIFY(qAbs(s.avgMs - 10.4) < 0.001);
        QVERIFY(qAbs(s.avgFps - 1000 / 10.4) < 0.01);
        QVERIFY(qAbs(s.low1 - 20.0) < 0.001);
        QVERIFY(qAbs(s.low01 - 20.0) < 0.001);
        QCOMPARE(computeFrameStats({}).frames, 0ull);
        QCOMPARE(computeFrameStats({0.f, -1.f}).frames, 0ull);
    }
    void compareRespectsNoise() {
        BenchmarkRun a, b;
        a.metrics = {{"x", "X", "u", true, 100, 1}, {"y", "Y", "u", true, 100, 1}, {"lat", "L", "ns", false, 80, 1}, {"n", "N", "u", true, 100, 12}, {"only", "O", "u", true, 5, 0}};
        b.metrics = {{"x", "X", "u", true, 102, 1}, {"y", "Y", "u", true, 110, 1}, {"lat", "L", "ns", false, 100, 1}, {"n", "N", "u", true, 110, 1}};
        const auto c = BenchmarkEngine::compare(a, b);
        QCOMPARE(c.size(), 4);
        QCOMPARE(c[0].verdict, Comparison::Noise);
        QCOMPARE(c[1].verdict, Comparison::Better);
        QCOMPARE(c[2].verdict, Comparison::Worse);     // hoehere Latenz ist schlechter
        QVERIFY(c[2].changePercent < 0);
        QCOMPARE(c[3].verdict, Comparison::Noise);     // grosse Streuung verdeckt 10 %
    }
    void median() {
        const auto m = BenchmarkEngine::summarize({"k", "n", "u"}, {5, 1, 3});
        QCOMPARE(m.value, 3.0);
        QVERIFY(qAbs(m.spreadPercent - 133.33) < 0.01);
    }
    void gpuInstanceNames() {
        auto g = parseGpuInstance("pid_4321_luid_0x00000001_0x0000D3F4_phys_0_eng_3_engtype_Compute_0");
        QVERIFY(g);
        QCOMPARE(g->pid, 4321u);
        QCOMPARE(g->luid, 0x10000D3F4ull);
        QCOMPARE(g->engine, 3);
        QCOMPARE(g->type, QString("Compute_0"));
        g = parseGpuInstance("luid_0x00000000_0x0000D3F4_phys_0");
        QVERIFY(g && g->luid == 0xD3F4 && g->engine == -1);
        QVERIFY(!parseGpuInstance("unsinn"));
    }
    void vdf() {
        const auto kv = GameLibrary::parseVdf("\"libraryfolders\"\n{\n \"0\"\n {\n  \"path\"\t\t\"D:\\\\Steam Lib\"\n  \"label\"\t\"\"\n }\n}");
        QVERIFY(kv.contains(qMakePair(QString("path"), QString("D:\\Steam Lib"))));
    }
    void epicBothFormats() {
        QTemporaryDir d;
        const auto put = [&](const QString& rel, const QByteArray& data) {
            QDir().mkpath(QFileInfo(d.filePath(rel)).path());
            QFile f(d.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(data) == data.size());
        };
        const auto line = [&](const char* id, const char* extra, const QString& dir, const char* exe) {
            return QString(R"({"installationId":"%1","itemId":"i%1","artifactId":"a%1",%2"dir":"%3","launchExecutable":"%4"})").arg(id, extra, d.filePath(dir), exe).toUtf8() + "\n";
        };
        for (const char* exe : {"rl/Binaries/Launcher.exe", "ue/Editor.exe", "alt/alt.exe", "neu/neu.exe"}) put(exe, "x");
        put("l/installations.jsonl", "{\"version\":1}\n" + line("1", "\"namespace\":\"n\",", "gibtsnicht", "Binaries/Launcher.exe") + line("1", "\"namespace\":\"n\",", "rl", "Binaries/Launcher.exe")
            + line("2", "\"namespace\":\"ue\",", "ue", "Editor.exe") + line("3", "\"parentInstallationId\":\"1\",", "rl", "Binaries/Launcher.exe")
            + line("4", "", "weg", "weg.exe") + line("5", "", "neu", "neu.exe") + "{kaputt\n");
        put("l/cache/prod/catalog-cache.json", R"({"items":{"i1":{"item":{"title":"Rocket League"}}}})");
        put("m/a.item", QString(R"({"AppName":"Alt","DisplayName":"Altes Spiel","InstallLocation":"%1","LaunchExecutable":"alt.exe"})").arg(d.filePath("alt")).toUtf8());
        put("m/b.item", QString(R"({"AppName":"a1","DisplayName":"Doppelt","InstallLocation":"%1","LaunchExecutable":"Binaries/Launcher.exe"})").arg(d.filePath("rl")).toUtf8());
        const auto l = GameLibrary::epicGames(d.filePath("m"), d.filePath("l"));
        QStringList names;
        for (const auto& g : l) names << g.name;
        QCOMPARE(names, (QStringList{"Rocket League", "neu", "Altes Spiel"}));   // ohne Katalogeintrag gilt der Ordnername
        QCOMPARE(l[0].id, QString("epic:a1"));
        QVERIFY(GameLibrary::epicGames({}, d.filePath("leer")).isEmpty());
    }
    void gameSearch() {
        const Game g{"epic:Sugar", QString::fromUtf8("Rocket League®"), "Epic Games", "D:/x", {}};
        for (const char* q : {"", "rocket", "rocketleague", "ROCKET league", "epic rocket", "league  "}) QVERIFY2(GameLibrary::matches(g, q), q);
        for (const char* q : {"fortnite", "steam rocket"}) QVERIFY2(!GameLibrary::matches(g, q), q);
        QVERIFY(GameLibrary::matches({"x", QString::fromUtf8("Pokémon"), "Steam", {}, {}}, "pokemon"));
    }
    void gameProcess() {
        const Game g{"steam:1", "Spiel", "Steam", "D:/Games/Foo", {}};
        win::ProcessInfo launcher, game, other;
        launcher.pid = 1; launcher.name = "FooLauncher.exe"; launcher.path = "D:\\Games\\Foo\\FooLauncher.exe"; launcher.workingSet = 900;
        game.pid = 2; game.name = "foo.exe"; game.path = "D:\\Games\\Foo\\bin\\foo.exe"; game.workingSet = 500;
        other.pid = 3; other.name = "x.exe"; other.path = "D:\\Games\\FooBar\\x.exe"; other.workingSet = 5000;
        const auto p = GameLibrary::findProcess(g, {launcher, game, other});
        QVERIFY(p);
        QCOMPARE(p->pid, 2u);
        const Game manual{"manual:1", "M", "Manuell", "D:/Games", "D:/Games/m.exe"};
        QVERIFY(!GameLibrary::findProcess(manual, {launcher, game, other}));
    }
    void roblox() {
        QTemporaryDir d;
        const auto file = [&](const QString& p) { QDir().mkpath(QFileInfo(d.filePath(p)).path()); QFile f(d.filePath(p)); QVERIFY(f.open(QIODevice::WriteOnly)); };
        QVERIFY(GameLibrary::robloxDir(d.path()).isEmpty());
        file("Roblox/Versions/version-a/RobloxStudioBeta.exe");   // nur Studio ist kein Spiel
        QVERIFY(GameLibrary::robloxDir(d.path()).isEmpty());
        file("Bloxstrap/Versions/version-b/RobloxPlayerBeta.exe");
        QCOMPARE(GameLibrary::robloxDir(d.path()), QDir::cleanPath(d.filePath("Bloxstrap")));
        file("Roblox/Versions/version-c/RobloxPlayerBeta.exe");
        QCOMPARE(GameLibrary::robloxDir(d.path()), QDir::cleanPath(d.filePath("Roblox")));

        const Game g{"roblox", "Roblox", "Roblox", d.filePath("Roblox"), {}};
        win::ProcessInfo studio, tray, player;
        studio.pid = 1; studio.name = "RobloxStudioBeta.exe"; studio.path = d.filePath("Roblox/Versions/version-a/RobloxStudioBeta.exe"); studio.hasWindow = true;
        tray.pid = 2; tray.name = "RobloxPlayerBeta.exe"; tray.path = d.filePath("Roblox/Versions/version-c/RobloxPlayerBeta.exe");
        player = tray; player.pid = 3; player.hasWindow = true; player.path = "C:/Program Files/WindowsApps/ROBLOXCorporation.RobloxGDK_9/RobloxPlayerBeta.exe";
        QVERIFY(!GameLibrary::findProcess(g, {studio, tray}));   // geschlossen, laeuft nur im Infobereich weiter
        const auto p = GameLibrary::findProcess(g, {studio, tray, player});
        QVERIFY(p && p->pid == 3u);
        QVERIFY(win::hasOwnAntiCheat("robloxplayerbeta.exe") && !win::hasOwnAntiCheat("RocketLeague.exe"));
        // Auch als Hintergrundprogramm eines anderen Spiels bleibt Roblox unangetastet.
        player.cpuPercent = 20;
        win::ProcessInfo other;
        other.pid = 9; other.name = "game.exe";
        QVERIFY(busyBackground({player}, other, {}).isEmpty());
    }
    void protectedProcesses() {
        const QString w = "C:/Windows";
        QVERIFY(!win::protectionReason("lsass.exe", "", w).isEmpty());
        QVERIFY(!win::protectionReason("MsMpEng.exe", "C:\\ProgramData\\x\\MsMpEng.exe", w).isEmpty());
        QVERIFY(!win::protectionReason("EasyAntiCheat.exe", "C:\\Games\\EasyAntiCheat.exe", w).isEmpty());
        QVERIFY(!win::protectionReason("foo.exe", "c:\\windows\\System32\\foo.exe", w).isEmpty());
        QVERIFY(win::protectionReason("foo.exe", "C:\\WindowsFake\\foo.exe", w).isEmpty());
        QVERIFY(win::protectionReason("spotify.exe", "C:\\Apps\\spotify.exe", w).isEmpty());
    }
    void registryAllowList() {
        const QString ap = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\";
        QVERIFY(RegistryValueHandler::isAllowed("HKCU|" + ap + "Run|Foo"));
        QVERIFY(RegistryValueHandler::isAllowed("HKLM|" + ap + "Run32|Foo"));
        QVERIFY(RegistryValueHandler::isAllowed("HKCU|Software\\Microsoft\\GameBar|AutoGameModeEnabled"));
        QVERIFY(!RegistryValueHandler::isAllowed("HKCU|Software\\Microsoft\\GameBar|Anderes"));
        QVERIFY(!RegistryValueHandler::isAllowed("HKCU|Software\\Microsoft\\Windows\\CurrentVersion\\Run|Fremd"));
        QVERIFY(!RegistryValueHandler::isAllowed("HKLM|SYSTEM\\CurrentControlSet\\Services\\Tcpip\\Parameters|TcpAckFrequency"));
        QVERIFY(!RegistryValueHandler::isAllowed("HKCU|" + ap + "Run|"));
        RegistryValueHandler h;
        QCOMPARE(h.write("HKCU|Software\\TitanTest|X", RegistryValueHandler::dword(1)).code, Result::Code::NotAllowed);
    }
    void startupState() {
        QVERIFY(StartupManager::approvedMeansEnabled({}));
        QVERIFY(StartupManager::approvedMeansEnabled(QByteArray::fromHex("020000000000000000000000")));
        QVERIFY(StartupManager::approvedMeansEnabled(QByteArray::fromHex("060000000000000000000000")));
        QVERIFY(!StartupManager::approvedMeansEnabled(QByteArray::fromHex("030000001122334455667788")));
        StartupItem i;
        i.changeKind = "registry";
        for (bool on : {true, false})
            QCOMPARE(StartupManager::approvedMeansEnabled(QByteArray::fromBase64(StartupManager::stateValue(i, on)["data"].toString().toLatin1())), on);
    }
    void commandLines() {
        QTemporaryDir d;
        const QString exe = QDir::toNativeSeparators(d.path() + "/mit leer zeichen.exe");
        QFile f(exe);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QCOMPARE(win::exeFromCommand("\"" + exe + "\" --min"), exe);
        QCOMPARE(win::exeFromCommand(exe + " --min"), exe);
        QCOMPARE(win::exeFromCommand("C:\\fehlt\\a b.exe /x"), QString("C:\\fehlt\\a b.exe"));
    }
    void networkEvaluation() {
        PingStats gw, net;
        gw.sent = gw.received = 10; gw.times.assign(10, 1.0);
        net.sent = 30; net.received = 27; net.times.assign(27, 20.0);
        auto f = NetworkAnalyzer::evaluate(gw, net, 12.0, false);
        QVERIFY(std::any_of(f.begin(), f.end(), [](const auto& x) { return !x.ok && x.title.contains("Paketverlust"); }));
        // Router ohne Ping-Antwort ist bei funktionierendem Internet kein Fehler
        gw = {}; gw.sent = 10; net.sent = 27;
        f = NetworkAnalyzer::evaluate(gw, net, 12.0, false);
        QVERIFY(std::all_of(f.begin(), f.end(), [](const auto& x) { return x.ok; }));
        net = {}; net.sent = 30;
        f = NetworkAnalyzer::evaluate(gw, net, std::nullopt, false);
        QVERIFY(!f.first().ok);
        net.times = {10, 20, 10};
        QCOMPARE(net.jitter(), 10.0);
    }
};
QTEST_GUILESS_MAIN(TestLogic)
#include "test_logic.moc"
