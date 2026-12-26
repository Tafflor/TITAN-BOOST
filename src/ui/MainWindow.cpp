#include "titan/core/Language.h"
#include "titan/ui/MainWindow.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include <dwmapi.h>

namespace titan::ui {
void startBoost(Page* p);
void showNews(QWidget* parent, const QString& lastSeen);
void selectReport(Page* p, qint64 id);

unsigned MainWindow::activateMessage() { static const UINT m = RegisterWindowMessageW(L"TitanBoostActivate"); return m; }

MainWindow::MainWindow(Application& a) : m_app(a), m_overlay(a) {
    setWindowTitle("TITAN BOOST " TITAN_VERSION);
    const QIcon icon(":/assets/titanboost.png");
    setWindowIcon(icon);
    setMinimumSize(880, 600);
    resize(1320, 860);

    auto* root = new QWidget;
    auto* h = new QHBoxLayout(root);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(0);
    m_sidebar = new QWidget;
    m_sidebar->setObjectName("sidebar");
    m_sidebar->setAttribute(Qt::WA_StyledBackground);
    auto* side = new QVBoxLayout(m_sidebar);
    side->setContentsMargins(10, 16, 10, 12);
    side->setSpacing(3);
    auto* logo = new QHBoxLayout;
    auto* mark = new QLabel;
    mark->setPixmap(icon.pixmap(32, 32));
    logo->addWidget(mark);
    m_brand = label("TITAN BOOST", "cardTitle");
    logo->addWidget(m_brand);
    logo->addWidget(m_version = label(TITAN_VERSION, "muted"));
    m_version->setToolTip(tx("Installierte Version"));
    logo->addStretch();
    logo->setContentsMargins(6, 0, 0, 12);
    logo->setSpacing(10);
    side->addLayout(logo);

    m_stack = new QStackedWidget;
    const auto add = [&](const QString& id, char16_t g, const QString& name, Page* p) {
        auto* b = new NavButton(g, name);
        connect(b, &QPushButton::clicked, this, [this, id] { open(id); });
        connect(p, &Page::navigate, this, [this](const QString& to) {
            if (to == "boost!") { open("boost"); startBoost(m_pages["boost"]); }
            else if (to == "gameboost!") startGameBoost();
            else if (to == "news!") showNews(this, TITAN_VERSION);
            else if (to == "restyle!") QTimer::singleShot(0, qApp, [] { QCoreApplication::exit(kRestyle); });
            else if (to.startsWith("report:")) { selectReport(m_pages["reports"], to.mid(7).toLongLong()); open("reports"); }
            else open(to);
        });
        side->addWidget(b);
        m_stack->addWidget(p);
        m_ids << id;
        m_nav[id] = b;
        m_pages[id] = p;
    };
    add("dashboard", glyph::dashboard, "Dashboard", createDashboard(a));
    add("boost", glyph::boost, tx("PC-Boost"), createBoostPage(a));
    add("gaming", glyph::gaming, "Gaming Booster", createGamingPage(a));
    add("monitor", glyph::monitor, tx("FPS-Monitor"), createMonitorPage(a));
    add("reports", glyph::reports, tx("Spielberichte"), createReportsPage(a));
    side->addSpacing(10);
    add("cpu", glyph::cpu, "CPU", createCpuPage(a));
    add("ram", glyph::ram, "RAM", createRamPage(a));
    add("gpu", glyph::gpu, "GPU", createGpuPage(a));
    side->addSpacing(10);
    add("windows", glyph::windows, "Windows", createWindowsPage(a));
    add("storage", glyph::storage, tx("Speicher"), createStoragePage(a));
    add("cleaner", glyph::cleaner, tx("Reiniger"), createCleanerPage(a));
    add("startup", glyph::startup, tx("Autostart"), createStartupPage(a));
    add("network", glyph::network, tx("Netzwerk"), createNetworkPage(a));
    add("benchmark", glyph::benchmark, "Benchmark", createBenchmarkPage(a));
    side->addStretch();
    add("restore", glyph::restore, tx("Wiederherstellung"), createRestorePage(a));
    add("settings", glyph::settings, tx("Einstellungen"), createSettingsPage(a));
    h->addWidget(m_sidebar);

    auto* right = new QVBoxLayout;
    right->setSpacing(0);
    auto* bar = new QWidget;
    bar->setObjectName("topbar");
    bar->setAttribute(Qt::WA_StyledBackground);
    bar->setFixedHeight(52);
    auto* bh = new QHBoxLayout(bar);
    bh->setContentsMargins(28, 0, 20, 0);
    bh->setSpacing(18);
    m_quick = label("", "muted");
    bh->addWidget(m_quick);
    bh->addStretch();
    bh->addWidget(m_gameBoost = button(tx("Boost starten"), "primary"));
    m_gameBoost->hide();
    connect(m_gameBoost, &QPushButton::clicked, this, [this] {
        m_app.meter.cancel();
        m_app.gaming.boosted() ? m_app.gaming.endBoost() : startGameBoost();
    });
    bh->addWidget(m_update = button(tx("Neues Update"), "primary"));
    m_update->hide();
    connect(m_update, &QPushButton::clicked, this, [this] { showUpdate(); });
    if (win::isElevated()) bh->addWidget(label("Administrator", "muted"));
    else {
        auto* adm = button(tx("Als Administrator starten"));
        adm->setToolTip(tx("Schaltet FPS-Messung, systemweite Autostart-Einträge und die Startzeitmessung frei"));
        connect(adm, &QPushButton::clicked, this, [] { if (win::relaunchElevated()) QCoreApplication::quit(); });
        bh->addWidget(m_admin = adm);
    }
    right->addWidget(bar);
    right->addWidget(m_stack, 1);
    h->addLayout(right, 1);
    setCentralWidget(root);

    m_tray.setIcon(icon);
    m_tray.setToolTip("TITAN BOOST " TITAN_VERSION);
    auto* menu = new QMenu(this);
    menu->addAction(tx("Öffnen"), this, [this] { showAndRaise(); });
    menu->addAction(tx("Beenden"), this, [this] { m_quit = true; close(); QCoreApplication::quit(); });
    m_tray.setContextMenu(menu);
    connect(&m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) { if (r == QSystemTrayIcon::Trigger) showAndRaise(); });
    m_tray.show();

    connect(&a, &Application::sample, this, &MainWindow::onSample);
    connect(&a.gaming, &GamingOptimizer::gameStarted, this, [this](const QString& name, quint32, bool boosted) {
        refreshGame();
        if (boosted) return;
        tell(name + tx(" erkannt"), tx("Klicke hier, um den Boost zu starten."), [this] { startGameBoost(); });
    });
    connect(&a.gaming, &GamingOptimizer::gameEnded, this, &MainWindow::refreshGame);
    connect(&a.gaming, &GamingOptimizer::boostChanged, this, &MainWindow::refreshGame);
    connect(&a.meter, &BoostMeter::finished, this, [this] {
        tell(tx("Boost-Messung fertig"), m_app.meter.text(), [this] { showAndRaise(); open("gaming"); });
    });
    connect(&a, &Application::gameReport, this, [this](qint64 id) {
        if (!m_app.settings.gameReport()) return;
        const auto s = m_app.recorder.load(id);
        if (!s || s->started.secsTo(s->ended) < 60) return;
        tell(tx("Spielbericht: ") + s->game, formatDuration(quint64(s->started.secsTo(s->ended))) + tx(" gespielt") + (s->frames ? QString(tx(", im Schnitt %1 FPS")).arg(s->frames->avgFps, 0, 'f', 0) : QString()) + tx(". Klicke hier für den Bericht."),
             [this, id] { showAndRaise(); selectReport(m_pages["reports"], id); open("reports"); });
    });
    connect(&a, &Application::gpuHot, this, [this](double c) {
        tell(tx("Grafikkarte ist heiß"), QString(tx("%1 °C seit mindestens 10 Sekunden. Prüfe Lüfter und Staub oder begrenze die FPS im Spiel.")).arg(c, 0, 'f', 0), [this] { showAndRaise(); open("gpu"); });
    });
    connect(&a.updater, &Updater::changed, this, [this] {
        refreshUpdate();
        const auto& u = m_app.updater;
        if (u.state() == Updater::Available && !u.message().isEmpty()) notify(this, tx("Update nicht installiert"), u.message());
    });
    refreshUpdate();
    connect(&a.updater, &Updater::found, this, [this](const QString& v) {
        tell(tx("Neues Update"), "TITAN BOOST " + v + tx(" ist da. Klicke hier, um es zu installieren."), [this] { showAndRaise(); showUpdate(); });
    });
    connect(&m_tray, &QSystemTrayIcon::messageClicked, this, [this] { if (const auto f = m_onMessage) f(); });
    connect(&a.updater, &Updater::quitRequested, this, [this] { m_quit = true; close(); QCoreApplication::quit(); });
    open("dashboard");

    const BOOL dark = !lightTheme();
    const COLORREF caption = RGB(color::sidebar.red(), color::sidebar.green(), color::sidebar.blue());
    const HWND w = reinterpret_cast<HWND>(winId());
    DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    DwmSetWindowAttribute(w, 35 /* DWMWA_CAPTION_COLOR, ab Windows 11 */, &caption, sizeof caption);
    // Ein zweiter, nicht erhoehter Start darf ein erhoehtes Fenster nach vorn holen.
    ChangeWindowMessageFilterEx(w, activateMessage(), MSGFLT_ALLOW, nullptr);
}

void MainWindow::open(const QString& id) {
    if (!m_pages.contains(id) || id == m_current) return;
    if (!m_current.isEmpty()) m_pages[m_current]->deactivated();
    m_current = id;
    m_nav[id]->setChecked(true);
    m_stack->setCurrentWidget(m_pages[id]);
    m_pages[id]->activated();
}

void MainWindow::refreshGame() {
    const auto& g = m_app.gaming;
    m_gameBoost->setVisible(g.gameRunning());
    if (g.gameRunning()) {
        const QString name = m_gameBoost->fontMetrics().elidedText(g.currentGame().name, Qt::ElideRight, 150);
        m_gameBoost->setText(name + (g.boosted() ? tx(": Boost beenden") : tx(": Boost starten")));
        m_gameBoost->setToolTip(g.boosted() ? g.boostLog().join("\n") : g.currentGame().name + tx(" läuft ohne Boost"));
    }
    // Im schmalen Fenster ist nicht genug Platz fuer beide Knoepfe.
    if (m_admin) m_admin->setVisible(!(g.gameRunning() && width() < 1080));
}

void MainWindow::refreshUpdate() {
    const auto& u = m_app.updater;
    m_update->setVisible(u.available().has_value());
    m_update->setEnabled(u.state() == Updater::Available);
    m_update->setText(u.state() == Updater::Downloading ? QString(tx("Update wird geladen, %1 %")).arg(u.percent())
                      : u.state() == Updater::Installing ? QString(tx("Update wird installiert …")) : tx("Neues Update ") + (u.available() ? u.available()->version : QString()));
}

void MainWindow::startGameBoost() {
    auto& g = m_app.gaming;
    if (!g.gameRunning() || g.boosted()) return;
    const bool ask = !m_app.settings.autoGameBoost() && !m_app.settings.autoBoostAsked();
    if (ask || !g.configured()) {
        showAndRaise();
        QString text = tx("TITAN BOOST optimiert ") + g.currentGame().name + tx(" und setzt nach dem Spielen alles zurück.");
        if (!g.configured()) text += tx("\n\nEmpfohlen und jetzt ausgewählt:\n• Energieprofil „Höchstleistung“, falls vorhanden\n• Leicht erhöhte Spielpriorität, außer ein Anti-Cheat läuft\n• Rechenintensive Hintergrundprogramme zurückstellen, sie laufen weiter\n\nAlles kannst du im Gaming Booster ändern.");
        if (ask) text += tx("\n\nSoll der Boost künftig bei jedem erkannten Spiel von selbst starten?");
        QMessageBox box(QMessageBox::NoIcon, tx("Spiel boosten"), text, QMessageBox::NoButton, this);
        box.setTextFormat(Qt::PlainText);
        auto* always = ask ? box.addButton(tx("Immer automatisch"), QMessageBox::AcceptRole) : nullptr;
        auto* once = box.addButton(ask ? tx("Nur dieses Mal") : tx("Boost starten"), QMessageBox::AcceptRole);
        auto* cancel = box.addButton(tx("Abbrechen"), QMessageBox::RejectRole);
        box.setDefaultButton(always ? always : once);
        box.setEscapeButton(cancel);
        box.exec();
        if (box.clickedButton() != always && box.clickedButton() != once) return;
        if (!g.configured()) g.useRecommended();
        m_app.settings.setAutoBoostAsked(true);
        if (always && box.clickedButton() == always) g.enableAutomatic();
    }
    g.boostNow();
}

void MainWindow::tell(const QString& title, const QString& text, std::function<void()> click) {
    m_onMessage = std::move(click);
    m_tray.showMessage(title, text, m_tray.icon());
}

void MainWindow::showUpdate() {
    const auto& u = m_app.updater;
    if (!u.available() || u.state() != Updater::Available) return;
    const auto i = *u.available();
    QString text = QString(tx("TITAN BOOST %1 ist da. Du hast Version %2.")).arg(i.version, TITAN_VERSION);
    if (!i.notes.isEmpty()) text += tx("\n\nNeu:\n") + i.notes;
    text += QString(tx("\n\nDownload: %1. TITAN BOOST startet danach neu, deine Einstellungen bleiben erhalten.")).arg(formatBytes(double(i.size)));
    if (m_app.gaming.gameRunning()) text += tx("\n\nEs läuft gerade ein Spiel. Installiere das Update besser danach.");
    if (confirm(this, tx("Neues Update"), text, tx("Jetzt installieren"))) m_app.updater.install();
}

void MainWindow::onSample(const SystemSnapshot& s, const std::vector<float>& frames) {
    for (auto* p : std::as_const(m_pages)) p->onSample(s, frames);
    m_overlay.onSample(s, frames);
    const auto* g = s.mainGpu();
    QString t = "CPU " + percent(s.cpu.load) + "    GPU " + percent(g ? g->load : std::nullopt) + "    RAM " + percent(s.ram.load);
    if (g && g->tempC) t += "    GPU " + value(g->tempC, "°C");
    if (const auto f = computeFrameStats(frames); f.frames) t += "    " + QString::number(f.avgFps, 'f', 0) + " FPS";
    m_quick->setText(t);
}

void MainWindow::showAndRaise() {
    setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    activateWindow();
}

void MainWindow::showEvent(QShowEvent* e) {
    QMainWindow::showEvent(e);
    // Nach einem Update einmal zeigen. Beim Start im Infobereich wartet das Fenster bis zum ersten Oeffnen.
    const QString seen = m_app.settings.newsSeen();
    if (seen == TITAN_VERSION) return;
    m_app.settings.setNewsSeen(TITAN_VERSION);
    QTimer::singleShot(500, this, [this, seen] { showNews(this, seen); });
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (!m_quit && m_app.settings.minimizeToTray()) { hide(); e->ignore(); return; }
    e->accept();
    QCoreApplication::quit();
}

void MainWindow::resizeEvent(QResizeEvent* e) {
    QMainWindow::resizeEvent(e);
    const bool compact = width() < 1080;
    m_sidebar->setFixedWidth(compact ? 64 : 222);
    m_brand->setVisible(!compact);
    m_version->setVisible(!compact);
    for (auto* b : std::as_const(m_nav)) b->setCompact(compact);
    refreshGame();
}

bool MainWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
    if (static_cast<MSG*>(message)->message == activateMessage()) { showAndRaise(); return true; }
    return QMainWindow::nativeEvent(type, message, result);
}
} // namespace titan::ui
