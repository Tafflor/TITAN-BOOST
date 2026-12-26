#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include "titan/ui/Page.h"

namespace titan::ui {
namespace {
QString fpsText(double v) { return numberLocale().toString(v, 'f', 1); }

class MonitorPage : public Page {
public:
    explicit MonitorPage(Application& a) : Page(a, tx("FPS-Monitor"), tx("Bildrate und Auslastung beim Spielen, mit Sitzungsvergleich")) {
        titleRow->addWidget(m_record = button(tx("Aufzeichnung starten"), "primary"), 0, Qt::AlignTop);
        auto* st = new Card;
        auto* h = new QHBoxLayout;
        h->addWidget(m_status = label("", nullptr, true), 1);
        h->addWidget(m_admin = button(tx("Als Administrator neu starten")));
        st->body->addLayout(h);
        content->addWidget(st);
        connect(m_admin, &QPushButton::clicked, this, [] { if (win::relaunchElevated()) QCoreApplication::quit(); });
        auto* grid = new CardGrid(300, 3);
        const auto chart = [&](const QString& t, const char* u, const QColor& c, double max, int dec = 0) {
            auto* ch = new Chart(t, u, c);
            ch->setFixedMax(max);
            ch->setDecimals(dec);
            ch->setCapacity(180);
            auto* card = new Card;
            card->body->addWidget(ch);
            grid->add(card);
            return ch;
        };
        m_fps = chart("FPS", "FPS", color::fps, 0);
        m_ft = chart(tx("Frametime"), "ms", color::fps, 0, 1);
        m_cpu = chart("CPU", "%", color::cpu, 100);
        m_gpu = chart("GPU", "%", color::gpu, 100);
        m_ram = chart("RAM", "%", color::ram, 100);
        m_vram = chart("VRAM", "%", color::gpu, 100);
        for (auto* c : {m_fps, m_ft}) c->setEmptyText(tx("Wartet auf ein Programm, das mit Direct3D zeichnet."));
        content->addWidget(grid);
        content->addWidget(m_temps = label("", "muted"));

        auto* play = new Card(tx("Beim Spielen"));
        auto* ov = new Toggle(tx("FPS-Overlay"));
        ov->setSilently(app.settings.overlay());
        connect(ov, &Toggle::toggled, this, [this](bool on) { app.settings.setOverlay(on); });
        play->body->addWidget(option(tx("FPS-Overlay"), tx("Zeigt FPS, CPU, GPU und Temperatur über dem Spiel. Funktioniert im Modus „Randlos“ oder „Fenster“, im exklusiven Vollbild ist es nicht zu sehen"), ov));
        auto* corner = new QComboBox;
        corner->addItems({tx("Oben links"), tx("Oben rechts"), tx("Unten links"), tx("Unten rechts")});
        corner->setCurrentIndex(app.settings.overlayCorner());
        corner->setAccessibleName(tx("Position des Overlays"));
        connect(corner, &QComboBox::activated, this, [this](int i) { app.settings.setOverlayCorner(i); });
        play->body->addWidget(option(tx("Position des Overlays"), tx("Ecke auf dem Bildschirm, auf dem das Spiel läuft"), corner));
        auto* rep = new Toggle(tx("Spielbericht"));
        rep->setSilently(app.settings.gameReport());
        connect(rep, &Toggle::toggled, this, [this](bool on) { app.settings.setGameReport(on); });
        play->body->addWidget(option(tx("Spielbericht"), tx("Meldet sich nach jeder Runde ab einer Minute mit FPS, Rucklern und Temperatur"), rep));
        auto* warm = new Toggle(tx("Temperatur-Warnung"));
        warm->setSilently(app.settings.tempWarning());
        connect(warm, &Toggle::toggled, this, [this](bool on) { app.settings.setTempWarning(on); });
        play->body->addWidget(option(tx("Temperatur-Warnung"), tx("Meldet sich, wenn die Grafikkarte 10 Sekunden lang zu heiß ist"), warm));
        auto* limit = new QComboBox;
        for (int c : {75, 80, 85, 90, 95}) limit->addItem(QString("%1 °C").arg(c), c);
        limit->setCurrentIndex(std::max(0, limit->findData(app.settings.tempLimit())));
        limit->setAccessibleName(tx("Temperaturgrenze"));
        connect(limit, &QComboBox::activated, this, [this, limit] { app.settings.setTempLimit(limit->currentData().toInt()); });
        play->body->addWidget(option(tx("Warnen ab"), tx("85 °C passen für die meisten Grafikkarten"), limit));
        content->addWidget(play);

        auto* ses = new Card(tx("Gespeicherte Sitzungen"));
        m_report = button(tx("Bericht"));
        m_open = button(tx("Verlauf ansehen"));
        m_compare = button(tx("Vergleichen"));
        m_delete = button(tx("Löschen …"));
        for (auto* b : {m_delete, m_compare, m_open, m_report}) { b->setEnabled(false); ses->header->addWidget(b); }
        ses->body->addWidget(label(tx("Markiere zwei Sitzungen mit Strg, um sie zu vergleichen."), "muted", true));
        m_table = new Table({tx("Programm"), tx("Beginn"), tx("Dauer"), tx("Ø FPS"), "1 % Low", tx("0,1 % Low"), tx("Ø CPU"), tx("Ø GPU"), "Boost"}, 0);
        m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        ses->body->addWidget(m_table);
        content->addWidget(ses);
        m_cmp = new Card(tx("Vergleich"));
        m_cmpTable = new Table({tx("Messwert"), "A", "B", tx("Unterschied")}, 0);
        m_cmp->body->addWidget(m_cmpNote = label("", "muted", true));
        m_cmp->body->addWidget(m_cmpTable);
        m_cmp->hide();
        content->addWidget(m_cmp);
        content->addWidget(label(tx("Die Messung liest Present-Ereignisse von Windows (ETW) und lädt nichts in das Spiel. Sie erfasst Direct3D 9 bis 12. Reine Vulkan- und OpenGL-Spiele melden sich dort meist nicht. 1 % Low ist die mittlere Bildrate der langsamsten 1 % aller Bilder."), "muted", true));
        content->addStretch();

        connect(m_record, &QPushButton::clicked, this, [this] {
            if (app.recorder.active()) {
                if (!app.stopRecording()) notify(this, tx("Nicht gespeichert"), tx("Eine Sitzung muss mindestens 10 Sekunden lang sein."));
            } else app.startRecording(m_name.isEmpty() ? "Desktop" : m_name);
        });
        connect(&app, &Application::recordingChanged, this, [this] { recordState(); });
        connect(&app, &Application::sessionSaved, this, [this] { load(); });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
            const auto n = m_table->selectionModel()->selectedRows().size();
            m_open->setEnabled(n == 1);
            m_report->setEnabled(n == 1);
            m_compare->setEnabled(n == 2);
            m_delete->setEnabled(n > 0);
        });
        connect(m_open, &QPushButton::clicked, this, [this] { if (const auto s = app.recorder.load(ids().value(0))) showHistory(this, *s); });
        connect(m_report, &QPushButton::clicked, this, [this] { emit navigate("report:" + QString::number(ids().value(0))); });
        connect(m_delete, &QPushButton::clicked, this, [this] {
            const auto l = ids();
            if (!confirm(this, tx("Sitzungen löschen"), QString(tx("%1 Sitzung(en) endgültig löschen?")).arg(l.size()), tx("Löschen"))) return;
            for (auto id : l) app.recorder.remove(id);
            m_cmp->hide();
            load();
        });
        connect(m_compare, &QPushButton::clicked, this, [this] { compare(); });
    }
    void activated() override { load(); recordState(); }
    void onSample(const SystemSnapshot& s, const std::vector<float>& frames) override {
        const double t = double(s.timestampMs) / 1000;
        const auto st = computeFrameStats(frames);
        m_fps->append(t, st.frames ? std::optional(st.avgFps) : std::nullopt);
        m_ft->append(t, st.frames ? std::optional(st.avgMs) : std::nullopt);
        m_cpu->append(t, s.cpu.load);
        m_ram->append(t, s.ram.load);
        const auto* g = s.mainGpu();
        m_gpu->append(t, g ? g->load : std::nullopt);
        m_vram->append(t, g && g->vramUsed && g->vramTotal ? std::optional(100.0 * double(*g->vramUsed) / double(g->vramTotal)) : std::nullopt);
        if (const quint32 pid = app.fps.target(); pid != m_pid) {
            m_pid = pid;
            m_name.clear();
            const auto h = win::makeHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
            wchar_t path[2048];
            DWORD n = DWORD(std::size(path));
            if (h && QueryFullProcessImageNameW(h.get(), 0, path, &n)) m_name = QFileInfo(QString::fromWCharArray(path, int(n))).completeBaseName();
        }
        if (app.gaming.gameRunning()) m_name = app.gaming.currentGame().name;
        if (!isVisible()) return;
        m_temps->setText(tx("Temperaturen: CPU ") + value(s.cpu.tempC, "°C") + " · GPU " + value(g ? g->tempC : std::nullopt, "°C"));
        const bool running = app.fps.status() == FpsMonitor::Status::Running;
        m_status->setText(app.fps.statusText() + (running ? (m_name.isEmpty() ? QString() : tx("\nGemessenes Programm: ") + m_name) : QString(tx("\nCPU-, GPU- und Speicherwerte funktionieren auch ohne diese Rechte."))));
        m_admin->setVisible(app.fps.status() == FpsMonitor::Status::AccessDenied);
        if (app.recorder.active()) recordState();
    }
private:
    void recordState() {
        m_record->setText(app.recorder.active() ? tx("Aufzeichnung beenden (") + formatDuration(quint64(app.recorder.elapsedSeconds())) + ")" : tx("Aufzeichnung starten"));
    }
    QList<qint64> ids() const {
        QList<qint64> l;
        for (const auto& i : m_table->selectionModel()->selectedRows()) l << m_table->item(i.row(), 0)->data(Qt::UserRole).toLongLong();
        return l;
    }
    void load() {
        const auto l = app.recorder.list();
        m_table->clearContents();
        m_table->setRowCount(int(l.size()));
        for (int i = 0; i < l.size(); ++i) {
            const auto& s = l[i];
            m_table->set(i, 0, s.game, s.id);
            m_table->set(i, 1, s.started.toString(tx("dd.MM.yy HH:mm")));
            m_table->set(i, 2, formatDuration(quint64(s.started.secsTo(s.ended))));
            m_table->set(i, 3, s.frames ? fpsText(s.frames->avgFps) : "–", {}, true);
            m_table->set(i, 4, s.frames ? fpsText(s.frames->low1) : "–", {}, true);
            m_table->set(i, 5, s.frames ? fpsText(s.frames->low01) : "–", {}, true);
            m_table->set(i, 6, percent(s.avgCpu), {}, true);
            m_table->set(i, 7, percent(s.avgGpu), {}, true);
            m_table->set(i, 8, s.boosted ? tx("ja") : tx("nein"));
        }
        m_table->updateGeometry();
    }
    void compare() {
        auto l = ids();
        if (l.size() != 2) return;
        std::sort(l.begin(), l.end());
        const auto a = app.recorder.load(l[0]), b = app.recorder.load(l[1]);
        if (!a || !b) return;
        m_cmpNote->setText(QString("A: %1, %2\nB: %3, %4%5").arg(a->game, a->started.toString(tx("dd.MM.yy HH:mm")), b->game, b->started.toString(tx("dd.MM.yy HH:mm")),
            a->game != b->game ? tx("\nAchtung: verschiedene Programme sind nicht direkt vergleichbar.") : tx("\nSzene, Grafikeinstellungen und Spielverlauf beeinflussen das Ergebnis stärker als kleine Systemänderungen.")));
        m_cmpTable->setRowCount(0);
        const auto add = [this](const QString& n, std::optional<double> x, std::optional<double> y, const QString& unit) {
            const int r = m_cmpTable->rowCount();
            m_cmpTable->insertRow(r);
            m_cmpTable->set(r, 0, n);
            m_cmpTable->set(r, 1, x ? value(x, unit, 1) : "–", {}, true);
            m_cmpTable->set(r, 2, y ? value(y, unit, 1) : "–", {}, true);
            m_cmpTable->set(r, 3, x && y ? QString("%1%2").arg(*y >= *x ? "+" : "", value(*y - *x, unit, 1)) : "–", {}, true);
        };
        const auto f = [](const std::optional<GameSession>& s, double FrameStats::*m) { return s->frames ? std::optional((*s->frames).*m) : std::nullopt; };
        add(tx("Durchschnitt"), f(a, &FrameStats::avgFps), f(b, &FrameStats::avgFps), "FPS");
        add("1 % Low", f(a, &FrameStats::low1), f(b, &FrameStats::low1), "FPS");
        add(tx("0,1 % Low"), f(a, &FrameStats::low01), f(b, &FrameStats::low01), "FPS");
        add(tx("Frametime"), f(a, &FrameStats::avgMs), f(b, &FrameStats::avgMs), "ms");
        add(tx("CPU-Last"), a->avgCpu, b->avgCpu, "%");
        add(tx("GPU-Last"), a->avgGpu, b->avgGpu, "%");
        add(tx("RAM-Belegung"), a->avgRam, b->avgRam, "%");
        add(tx("Höchste GPU-Temperatur"), a->maxGpuTemp, b->maxGpuTemp, "°C");
        m_cmp->show();
    }
    QPushButton *m_record, *m_admin, *m_open, *m_report, *m_compare, *m_delete;
    QLabel *m_status, *m_temps, *m_cmpNote;
    Chart *m_fps, *m_ft, *m_cpu, *m_gpu, *m_ram, *m_vram;
    Table *m_table, *m_cmpTable;
    Card* m_cmp;
    quint32 m_pid = 0;
    QString m_name;
};
} // namespace
Page* createMonitorPage(Application& a) { return new MonitorPage(a); }
} // namespace titan::ui
