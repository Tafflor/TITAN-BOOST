#include "titan/core/Language.h"
#include "titan/core/Application.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include "titan/ui/MainWindow.h"
#include <QApplication>
#include <QMessageBox>

int main(int argc, char** argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    QApplication qt(argc, argv);
    QApplication::setApplicationName("TITAN BOOST");
    QApplication::setApplicationVersion(TITAN_VERSION);
    QApplication::setQuitOnLastWindowClosed(false);
    const QStringList args = QApplication::arguments();

    // Nach "Als Administrator starten": warten, bis die alte Instanz ihre Aenderungen zurueckgesetzt hat.
    if (const auto i = args.indexOf("--wait-pid"); i > 0 && i + 1 < args.size())
        if (const auto h = titan::win::makeHandle(OpenProcess(SYNCHRONIZE, FALSE, args[i + 1].toUInt()))) WaitForSingleObject(h.get(), 15000);

    const auto mutex = titan::win::makeHandle(CreateMutexW(nullptr, FALSE, L"Local\\TitanBoostSingleInstance"));
    const bool second = GetLastError() == ERROR_ALREADY_EXISTS || !mutex;
    if (second) {
        if (!args.contains("--revert-temporary")) PostMessageW(HWND_BROADCAST, titan::ui::MainWindow::activateMessage(), 0, 0);
        return args.contains("--revert-temporary") ? 1 : 0;
    }

    titan::ui::applyTheme(qt);
    titan::Application app(titan::Application::defaultDataDir());
    QString error;
    if (!app.init(&error)) {
        QMessageBox::critical(nullptr, "TITAN BOOST", titan::tx("TITAN BOOST kann nicht starten.\n\n") + error);
        return 2;
    }
    if (args.contains("--revert-temporary")) return 0;   // init() hat bereits aufgeraeumt

    // Beim Abmelden oder Herunterfahren beendet Windows das Programm ohne Destruktoren. Die laufende Runde vorher sichern.
    QObject::connect(&qt, &QGuiApplication::commitDataRequest, &app, [&app] { if (app.recorder.active()) app.stopRecording(); }, Qt::DirectConnection);

    const auto style = [&] {
        titan::setEnglish(app.settings.english());
        titan::ui::applyTheme(qt, app.settings.lightTheme());
    };
    style();
    int rc = 0;
    QByteArray geometry;
    QString page;
    do {
        titan::ui::MainWindow window(app);
        if (rc == titan::ui::MainWindow::kRestyle) {
            window.restoreGeometry(geometry);
            window.open(page);
        } else app.start();
        if (rc || !args.contains("--tray")) window.show();
        rc = QApplication::exec();
        if (rc == titan::ui::MainWindow::kRestyle) {
            geometry = window.saveGeometry();
            page = window.currentPage();
            style();
        }
    } while (rc == titan::ui::MainWindow::kRestyle);
    titan::Log::info("app", "Beendet");
    return rc;
}
