// Aufruf: ui_snapshot <Zielordner> <Breite> <Hoehe> [Seite ...]
// Rendert Seiten mit echten Messwerten. Analysen laufen mit, geaendert oder geloescht wird nichts.
#include "titan/ui/MainWindow.h"
#include <QListWidget>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QProcess>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
using namespace titan;

static void wait(int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); }
static void waitFor(int ms, const std::function<bool()>& done) { for (int t = 0; t < ms && !done(); t += 200) wait(200); wait(300); }

int main(int argc, char** argv) {
    QApplication qt(argc, argv);
    ui::applyTheme(qt);
    const QStringList args = qt.arguments();
    if (args.size() < 4) return 2;
    QDir().mkpath(args[1]);
    QTemporaryDir data;   // eigene Datenbank, keine Vermischung mit echten Daten
    // TITAN_UPDATE_TEST: Adresse eines lokalen Update-Servers. "update" und "install" pruefen damit den Ablauf.
    Application app(data.path(), qEnvironmentVariable("TITAN_UPDATE_TEST"));
    QString err;
    if (!app.init(&err)) return 1;
    app.settings.setNewsSeen(args.contains("news") ? "1.4.0" : TITAN_VERSION);   // "news": wie nach einem Update von 1.4.0
    // TITAN_STYLE: "light", "en" oder beides
    const auto style = [&](bool light, bool en) { app.settings.setLightTheme(light); app.settings.setEnglish(en); setEnglish(en); ui::applyTheme(qt, light); };
    const QString look = qEnvironmentVariable("TITAN_STYLE");
    if (args.contains("restyle")) {   // Fenster mehrfach neu aufbauen, wie beim Wechsel von Design und Sprache
        app.start();
        for (int i = 0; i < 6; ++i) {
            style(i & 1, i & 2);
            ui::MainWindow t(app);
            t.setAttribute(Qt::WA_DontShowOnScreen);
            t.show();
            for (const auto& id : t.pageIds()) { t.open(id); wait(60); }
            emit static_cast<ui::Page*>(t.findChild<QStackedWidget*>()->currentWidget())->navigate("restyle!");
            if (qt.exec() != ui::MainWindow::kRestyle) puts("Umschalten FEHLER");
        }
        puts("Umschalten ok");
    }
    style(look.contains("light"), look.contains("en"));
    ui::MainWindow w(app);
    w.setAttribute(Qt::WA_DontShowOnScreen);
    w.resize(args[2].toInt(), args[3].toInt());
    w.show();
    app.start();
    const QStringList pages = args.size() > 4 ? args.mid(4) : w.pageIds();
    auto* stack = w.findChild<QStackedWidget*>();
    wait(pages.contains("dashboard") ? 5000 : 1500);
    for (const auto& arg : pages) {   // "gaming:text" fuellt das erste Eingabefeld der Seite
        const QString id = arg.section(':', 0, 0);
        if (id == "news") {
            waitFor(3000, [&] { return w.findChild<QDialog*>("news"); });
            auto* d = w.findChild<QDialog*>("news");
            printf("Fenster %s\n", d ? "offen" : "FEHLT");
            if (d) { d->grab().save(args[1] + "/news.png"); d->close(); }
            wait(300);
            w.hide();
            w.show();
            wait(1200);
            printf("Erneut geoeffnet: %s\n", w.findChild<QDialog*>("news") ? "FEHLER" : "nein");
            continue;
        }
        if (id == "restyle") continue;
        if (id == "report") {
            const auto add = [&](const char* stats, int ago) { qint64 n = 0; const auto t = QDateTime::currentDateTime().addSecs(-ago);
                app.db.exec("INSERT INTO game_sessions(game,started,ended,boosted,stats,series) VALUES(?,?,?,?,?,?)", {"Testspiel", t.toMSecsSinceEpoch(), t.addSecs(1500).toMSecsSinceEpoch(), 1, stats, "[[0,240,4.1,40,60,70,30,null,70]]"}, &n); return n; };
            add(R"({"frames":300000,"avgFps":214.2,"avgMs":4.7,"low1":121,"low01":80,"stutters":60,"cpu":41,"gpu":55,"ram":70,"gpuTempMax":74})", 90000);
            const auto n = add(R"({"frames":360000,"avgFps":241.7,"avgMs":4.1,"low1":150,"low01":90,"stutters":35,"cpu":44,"gpu":63,"ram":71,"gpuTempMax":77})", 2000);
            for (int i = 0; i < 10; ++i) add(R"({"frames":300000,"avgFps":198,"avgMs":5,"low1":110,"low01":70,"cpu":41,"gpu":55,"ram":70})", 200 + i);
            w.open("dashboard");
            emit static_cast<ui::Page*>(stack->currentWidget())->navigate("report:" + QString::number(n));
            wait(500);
            auto* l = w.findChild<QListWidget*>("reports");
            printf("Berichte: %d Zeilen, gewaehlt %s\n", l->count(), l->currentItem() && l->currentItem()->data(Qt::UserRole).toLongLong() == n ? "richtig" : "FALSCH");
            w.grab().save(args[1] + "/report.png");
            continue;
        }
        if (id == "overlay") {   // kurz echt anzeigen: darf weder Fokus noch Mausklicks nehmen
            ui::Overlay o(app);
            o.setRows({{"FPS", "241", ui::color::text}, {"CPU", "45 %", ui::color::text}, {"GPU", "63 %", ui::color::text}, {"GPU-Temp.", "! 87 °C", ui::color::critical}, {"RAM", "71 %", ui::color::text}});
            const HWND before = GetForegroundWindow();
            for (int c = 0; c < 4; ++c) {
                o.placeOver(before, c);
                RECT r{};
                GetWindowRect(HWND(o.winId()), &r);
                printf("Ecke %d: %ld,%ld bis %ld,%ld\n", c, r.left, r.top, r.right, r.bottom);
            }
            const auto ex = GetWindowLongPtrW(HWND(o.winId()), GWL_EXSTYLE);
            printf("Topmost %d, durchlaessig %d, ohne Fokus %d, Vordergrund gleich %d\n", !!(ex & WS_EX_TOPMOST), !!(ex & WS_EX_TRANSPARENT), !!(ex & WS_EX_NOACTIVATE), before == GetForegroundWindow());
            o.grab().save(args[1] + "/overlay.png");
            wait(700);
            printf("Ohne Spiel sichtbar: %d\n", o.isVisible());
            continue;
        }
        if (id == "game") {   // Testprozess als Spiel: Knopf, Abfrage und aktiver Boost. Das Energieprofil bleibt unberuehrt.
            const QString exe = data.path() + "/titantestgame.exe";
            QFile::copy("C:/Windows/System32/PING.EXE", exe);
            QProcess g;
            g.start(exe, {"-n", "60", "127.0.0.1"});
            app.library.addManual("Rocket League Testspiel", exe);
            app.gaming.refreshLibrary();
            waitFor(12000, [&] { return app.gaming.gameRunning(); });
            w.open("gaming");
            wait(500);
            w.grab().save(args[1] + "/game.png");
            QPushButton* go = nullptr;
            for (auto* b : w.findChildren<QPushButton*>()) if (b->text().endsWith(tx(": Boost starten"))) go = b;
            printf("Knopf %s\n", go && go->isVisible() ? "sichtbar" : "FEHLT");
            QTimer::singleShot(600, [&] { if (auto* d = QApplication::activeModalWidget()) { d->grab().save(args[1] + "/game_dialog.png"); d->close(); } });
            if (go) go->click();
            printf("Nach Abbrechen: Boost %d, Auto %d, gewaehlt %d\n", app.gaming.boosted(), app.settings.autoGameBoost(), app.gaming.configured());
            app.settings.setRaiseGamePriority(true);
            app.settings.setAutoBackground(false);
            QTimer::singleShot(600, [&] { if (auto* d = QApplication::activeModalWidget()) for (auto* b : d->findChildren<QPushButton*>()) if (b->text() == tx("Immer automatisch")) { b->click(); break; } });
            if (go) go->click();
            waitFor(5000, [&] { return app.gaming.boosted(); });
            printf("Nach Immer automatisch: Boost %d, Auto %d\n", app.gaming.boosted(), app.settings.autoGameBoost());
            w.grab().save(args[1] + "/game_boost.png");
            g.kill();
            g.waitForFinished();
            waitFor(12000, [&] { return !app.gaming.gameRunning(); });
            printf("Nach Spielende: Boost %d, Knopf %d\n", app.gaming.boosted(), go && go->isVisible());
            continue;
        }
        if (id == "update" || id == "install") {
            waitFor(15000, [&] { return app.updater.state() >= Updater::UpToDate; });
            printf("Zustand %d %s\n", app.updater.state(), qPrintable(app.updater.message()));
            if (id == "install") {
                const HANDLE running = CreateMutexW(nullptr, FALSE, L"TitanBoostTestInstance");   // Setup muss darauf warten
                QEventLoop l;
                QObject::connect(&app.updater, &Updater::quitRequested, &l, &QEventLoop::quit);
                QTimer::singleShot(30000, &l, &QEventLoop::quit);
                app.updater.install();
                l.exec();
                printf("Nach Installation: Zustand %d %s\n", app.updater.state(), qPrintable(app.updater.message()));
                wait(4000);
                CloseHandle(running);
                return app.updater.state() == Updater::Installing ? 0 : 1;
            }
            w.open("dashboard");
            wait(500);
            w.grab().save(args[1] + "/update.png");
            QTimer::singleShot(600, [&] { if (auto* d = QApplication::activeModalWidget()) { d->grab().save(args[1] + "/update_dialog.png"); d->close(); } });
            for (auto* b : w.findChildren<QPushButton*>()) if (b->text().startsWith(tx("Neues Update"))) { b->click(); break; }
            wait(300);
            continue;
        }
        w.open(id);
        auto* page = stack->currentWidget();
        const auto click = [&](const QString& text) {
            for (auto* b : page->findChildren<QAbstractButton*>()) if (b->text() == text) { b->click(); return b; }
            return static_cast<QAbstractButton*>(nullptr);
        };
        if (id == "boost") { auto* b = click(tx("BOOST")); waitFor(30000, [&] { return b->isEnabled(); }); }
        else if (id == "cleaner") { auto* b = click(tx("Analysieren")); waitFor(30000, [&] { return b->isEnabled(); }); }
        else if (id == "network") { auto* b = click(tx("Test starten")); waitFor(40000, [&] { return b->text() == tx("Test starten"); }); }
        else if (id == "benchmark") for (int i = 0; i < 2; ++i) { auto* b = click(tx("Benchmark starten")); waitFor(60000, [&] { return b->text() == tx("Benchmark starten"); }); }
        else if (id == "storage") {   // "storage:SSD C:" misst das Laufwerk mit diesem Knopf
            waitFor(5000, [&] { for (auto* b : page->findChildren<QPushButton*>()) if (b->text().startsWith("SSD") || b->text().startsWith("HDD")) return true; return false; });
            QPushButton* go = nullptr;
            for (auto* b : page->findChildren<QPushButton*>()) if (arg.contains(':') && b->text().startsWith(arg.section(':', 1))) go = b;
            if (go) { QElapsedTimer t; t.start(); go->click(); waitFor(55000, [&] { return go->isEnabled(); }); printf("Messung %lld ms\n", t.elapsed()); }
        }
        else wait(id == "cpu" ? 5500 : id == "gaming" ? 3000 : 1500);
        if (id != "storage" && arg.contains(':')) if (auto* e = page->findChild<QLineEdit*>()) { e->setText(arg.section(':', 1)); wait(300); }
        w.grab().save(args[1] + "/" + id + ".png");
        if (id == "storage") for (const char* tab : {"Größte Dateien", "Dateitypen"}) { click(tx(tab)); wait(300); w.grab().save(args[1] + "/storage_" + QString(tab).left(3) + ".png"); }
        if (auto* s = qobject_cast<QScrollArea*>(page)) s->widget()->grab().save(args[1] + "/" + id + "_full.png");
    }
    return 0;
}
