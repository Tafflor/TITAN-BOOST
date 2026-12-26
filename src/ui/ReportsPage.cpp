#include "titan/core/Language.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/ui/Page.h"
#include <QListWidget>

namespace titan::ui {
namespace {
class SessionDialog : public QDialog {
public:
    SessionDialog(QWidget* parent, const GameSession& s) : QDialog(parent) {
        setWindowTitle(s.game + " · " + s.started.toString(tx("dd.MM.yyyy HH:mm")));
        resize(980, 640);
        auto* scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto* w = new QWidget;
        w->setObjectName("page");
        auto* v = new QVBoxLayout(w);
        scroll->setWidget(w);
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->addWidget(scroll);
        auto* grid = new CardGrid(380, 2);
        const auto chart = [&](const QString& title, const char* unit, const QColor& c, std::optional<double> SessionSample::*m, double max) {
            std::vector<std::pair<double, std::optional<double>>> d;
            for (const auto& x : s.series) d.emplace_back(x.t, x.*m);
            auto* ch = new Chart(title, unit, c);
            ch->setFixedMax(max);
            ch->setEmptyText(tx("In dieser Sitzung nicht gemessen"));
            ch->setSeries(d);
            auto* card = new Card;
            card->body->addWidget(ch);
            grid->add(card);
        };
        chart("FPS", "FPS", color::fps, &SessionSample::fps, 0);
        chart(tx("Frametime"), "ms", color::fps, &SessionSample::frameMs, 0);
        chart("CPU", "%", color::cpu, &SessionSample::cpu, 100);
        chart("GPU", "%", color::gpu, &SessionSample::gpu, 100);
        chart("RAM", "%", color::ram, &SessionSample::ram, 100);
        chart(tx("GPU-Temperatur"), "°C", color::gpu, &SessionSample::gpuTemp, 100);
        v->addWidget(grid);
        v->addStretch();
    }
};

/// Links alle gespeicherten Runden, rechts der Bericht der gewaehlten.
class ReportsPage : public Page {
public:
    explicit ReportsPage(Application& a) : Page(a, tx("Spielberichte"), tx("Deine letzten Runden mit FPS, Rucklern und Temperatur")) {
        auto* h = new QHBoxLayout;
        h->setSpacing(16);
        auto* left = new Card(tx("Letzte Runden"));
        left->setFixedWidth(226);
        m_list = new QListWidget;
        m_list->setObjectName("reports");
        m_list->setAccessibleName(tx("Letzte Runden"));
        m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        m_list->setFixedHeight(10 * kRow + 4);   // die zehn neuesten Runden ohne Scrollen
        left->body->addWidget(m_list);
        left->body->setContentsMargins(8, 14, 8, 8);
        h->addWidget(left, 0, Qt::AlignTop);
        auto* right = new Card;
        m_view = new QVBoxLayout;
        m_view->setSpacing(14);
        right->body->addLayout(m_view);
        m_buttons = new QWidget;
        auto* row = new QHBoxLayout(m_buttons);
        row->setContentsMargins(0, 8, 0, 0);
        auto* more = button(tx("Verlauf ansehen"));
        auto* del = button(tx("Löschen …"));
        row->addWidget(more);
        row->addStretch();
        row->addWidget(del);
        right->body->addWidget(m_buttons);
        h->addWidget(right, 1, Qt::AlignTop);
        content->addLayout(h);
        content->addStretch();
        connect(more, &QPushButton::clicked, this, [this] { if (const auto s = app.recorder.load(selected())) showHistory(this, *s); });
        connect(del, &QPushButton::clicked, this, [this] {
            if (!confirm(this, tx("Bericht löschen"), tx("Diesen Spielbericht endgültig löschen?"), tx("Löschen"))) return;
            app.recorder.remove(selected());
            load(0);
        });
        connect(m_list, &QListWidget::currentItemChanged, this, [this] { show(); });
        connect(&app, &Application::sessionSaved, this, [this] { if (isVisible()) load(selected()); });
    }
    void activated() override { load(m_wanted ? m_wanted : selected()); m_wanted = 0; }
    void select(qint64 id) { if (isVisible()) load(id); else m_wanted = id; }
private:
    static constexpr int kRow = 54;
    qint64 selected() const { return m_list->currentItem() ? m_list->currentItem()->data(Qt::UserRole).toLongLong() : 0; }
    void load(qint64 wanted) {
        {
            const QSignalBlocker quiet(m_list);
            m_list->clear();
            int row = 0;
            for (const auto& s : app.recorder.list()) {
                auto* i = new QListWidgetItem(m_list->fontMetrics().elidedText(s.game, Qt::ElideRight, 176) + "\n" + s.started.toString(tx("dd.MM.yy HH:mm")) + (s.frames ? "  ·  " + formatNumber(s.frames->avgFps, 0) + " FPS" : QString()), m_list);
                i->setData(Qt::UserRole, s.id);
                i->setToolTip(s.game);
                i->setSizeHint({0, kRow});
                if (s.id == wanted) row = m_list->count() - 1;
            }
            if (m_list->count()) m_list->setCurrentRow(row);
        }
        show();
    }
    void show() {
        clearLayout(m_view);
        const auto found = app.recorder.load(selected());
        m_buttons->setVisible(found.has_value());
        if (!found) {
            m_view->addWidget(label(tx("Noch keine Spielberichte"), "cardTitle"));
            m_view->addWidget(label(tx("Lass TITAN BOOST beim Spielen geöffnet. Nach dem Ende eines erkannten Spiels steht der Bericht hier."), "muted", true));
            return;
        }
        const auto& s = *found;
        const auto p = app.recorder.previous(s);
        m_view->addWidget(label(s.game, "title", true));
        m_view->addWidget(label(s.started.toString(tx("dd.MM.yyyy HH:mm")) + "  ·  " + formatDuration(quint64(s.started.secsTo(s.ended))) + tx(" gespielt") + (s.boosted ? tx("  ·  mit Boost") : tx("  ·  ohne Boost")), "muted", true));
        auto* t = new Table({tx("Messwert"), tx("Diese Runde"), tx("Letzte Runde"), tx("Unterschied")}, 0);
        const auto add = [t](const QString& n, std::optional<double> x, std::optional<double> y, const QString& unit, int dec) {
            const int r = t->rowCount();
            t->insertRow(r);
            t->set(r, 0, n);
            t->set(r, 1, x ? value(x, unit, dec) : "–", {}, true);
            t->set(r, 2, y ? value(y, unit, dec) : "–", {}, true);
            t->set(r, 3, x && y ? (*x >= *y ? "+" : "") + value(*x - *y, unit, dec) : "–", {}, true);
        };
        const auto f = [](const GameSession& g, double FrameStats::*m) { return g.frames ? std::optional((*g.frames).*m) : std::nullopt; };
        const auto old = [&](auto get) { return p ? get(*p) : std::optional<double>(); };
        const auto perMin = [](const GameSession& g) -> std::optional<double> {
            const double min = double(g.started.secsTo(g.ended)) / 60;
            return g.stutters && min > 0 ? std::optional(double(*g.stutters) / min) : std::nullopt;
        };
        add(tx("Durchschnitt"), f(s, &FrameStats::avgFps), old([&](const auto& g) { return f(g, &FrameStats::avgFps); }), "FPS", 0);
        add(tx("Langsamste 1 %"), f(s, &FrameStats::low1), old([&](const auto& g) { return f(g, &FrameStats::low1); }), "FPS", 0);
        add(tx("Ruckler pro Minute"), perMin(s), old(perMin), "", 1);
        add(tx("CPU-Last"), s.avgCpu, old([](const auto& g) { return g.avgCpu; }), "%", 0);
        add(tx("GPU-Last"), s.avgGpu, old([](const auto& g) { return g.avgGpu; }), "%", 0);
        add(tx("Max. GPU-Temp."), s.maxGpuTemp, old([](const auto& g) { return g.maxGpuTemp; }), "°C", 0);
        m_view->addWidget(t);
        m_view->addWidget(label(summary(s, p), nullptr, true));
        m_view->addWidget(label(tx("Karte, Grafikeinstellungen und Spielverlauf beeinflussen die Werte. Ein Ruckler ist ein Bild, das deutlich länger dauert als die Bilder davor."), "muted", true));
    }
    static QString summary(const GameSession& s, const std::optional<GameSession>& p) {
        if (!s.frames) return tx("FPS wurden nicht gemessen. Dafür braucht TITAN BOOST Administratorrechte und ein Spiel mit Direct3D.");
        if (!p || !p->frames) return tx("Das ist die erste gemessene Runde. Beim nächsten Mal siehst du hier den Vergleich.");
        const double c = s.frames->avgFps / p->frames->avgFps * 100 - 100;
        if (std::abs(c) < 3) return tx("Die FPS sind praktisch gleich geblieben.");
        return QString(tx("Im Schnitt %1 % %2 FPS als in der letzten Runde.")).arg(formatNumber(std::abs(c), 0), c > 0 ? tx("mehr") : tx("weniger"));
    }
    QListWidget* m_list;
    QVBoxLayout* m_view;
    QWidget* m_buttons;
    qint64 m_wanted = 0;
};
} // namespace
void showHistory(QWidget* parent, const GameSession& s) { SessionDialog(parent, s).exec(); }
void selectReport(Page* p, qint64 id) { static_cast<ReportsPage*>(p)->select(id); }
Page* createReportsPage(Application& a) { return new ReportsPage(a); }
} // namespace titan::ui
