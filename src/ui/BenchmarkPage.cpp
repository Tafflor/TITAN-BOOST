#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/ui/Page.h"

namespace titan::ui {
namespace {
QString number(double v) { return numberLocale().toString(v, 'f', v < 100 ? 1 : 0); }

class BenchmarkPage : public Page {
public:
    explicit BenchmarkPage(Application& a) : Page(a, "Benchmark", tx("Vorher-Nachher-Vergleich mit offen ausgewiesener Messstreuung")) {
        auto* c = new Card(tx("Messung"));
        c->body->addWidget(label(tx("Schließe andere Programme und lass den PC während der Messung in Ruhe. Sie dauert etwa 20 Sekunden und legt kurz eine Testdatei mit 256 MB an."), "muted", true));
        auto* row = new QHBoxLayout;
        m_label = new QLineEdit;
        m_label->setAccessibleName(tx("Bezeichnung der Messung"));
        m_label->setPlaceholderText(tx("Bezeichnung, z. B. Vorher"));
        row->addWidget(m_label, 1);
        row->addWidget(m_run = button(tx("Benchmark starten"), "primary"));
        c->body->addLayout(row);
        c->body->addWidget(m_state = label("", "muted", true));
        c->body->addWidget(m_bar = new QProgressBar);
        m_bar->setTextVisible(false);
        m_bar->hide();
        content->addWidget(c);

        auto* r = new Card(tx("Ergebnis und Vergleich"));
        auto* pick = new QHBoxLayout;
        pick->addWidget(label(tx("Vorher"), "muted"));
        pick->addWidget(m_a = new QComboBox, 1);
        pick->addWidget(label(tx("Nachher"), "muted"));
        pick->addWidget(m_b = new QComboBox, 1);
        m_del = button(tx("Nachher löschen …"));
        pick->addWidget(m_del);
        r->body->addLayout(pick);
        r->body->addWidget(m_table = new Table({"Test", tx("Vorher"), tx("Nachher"), tx("Streuung"), tx("Veränderung")}, 0));
        r->body->addWidget(m_notes = label("", "muted", true));
        content->addWidget(r);
        content->addWidget(label(tx("Jeder Test läuft dreimal, angezeigt wird der mittlere Wert. Unterschiede innerhalb der Streuung, mindestens aber 3 %, gelten nicht als Verbesserung. Es gibt keine Gesamtpunktzahl, weil sie echte Unterschiede verdecken würde. Spiele misst du im FPS-Monitor."), "muted", true));
        content->addStretch();
        connect(m_run, &QPushButton::clicked, this, [this] { run(); });
        connect(m_a, &QComboBox::currentIndexChanged, this, [this] { show(); });
        connect(m_b, &QComboBox::currentIndexChanged, this, [this] { show(); });
        connect(m_del, &QPushButton::clicked, this, [this] {
            const int i = m_b->currentIndex();
            if (i < 0 || !confirm(this, tx("Messung löschen"), tx("„") + m_b->currentText() + tx("“ endgültig löschen?"), tx("Löschen"))) return;
            app.benchmark.remove(m_runs[i].id);
            load();
        });
    }
    ~BenchmarkPage() override { *m_cancel = true; }
    void activated() override { if (!m_busy) load(); }
private:
    void load() {
        m_runs = app.benchmark.list();
        const QSignalBlocker x(m_a), y(m_b);
        m_a->clear();
        m_b->clear();
        for (const auto& r : m_runs) {
            const QString t = r.label + "  ·  " + r.created.toString(tx("dd.MM.yy HH:mm"));
            m_a->addItem(t);
            m_b->addItem(t);
        }
        m_b->setCurrentIndex(m_runs.isEmpty() ? -1 : 0);
        m_a->setCurrentIndex(m_runs.size() > 1 ? 1 : m_runs.size() - 1 == 0 ? 0 : -1);
        m_del->setEnabled(!m_runs.isEmpty());
        show();
    }
    void show() {
        const int a = m_a->currentIndex(), b = m_b->currentIndex();
        m_table->setRowCount(0);
        if (a < 0 || b < 0) { m_notes->setText(tx("Noch keine Messung vorhanden.")); m_table->hide(); return; }
        m_table->show();
        const auto& after = m_runs[b];
        const auto cmp = BenchmarkEngine::compare(m_runs[a], after);
        m_table->setRowCount(int(after.metrics.size()));
        for (int i = 0; i < after.metrics.size(); ++i) {
            const auto& m = after.metrics[i];
            const auto c = std::find_if(cmp.begin(), cmp.end(), [&](const auto& x) { return x.after.key == m.key; });
            m_table->set(i, 0, tx(m.name) + (m.higherIsBetter ? "" : tx("  (niedriger ist besser)")));
            m_table->set(i, 1, c != cmp.end() && a != b ? number(c->before.value) + " " + m.unit : "–", {}, true);
            m_table->set(i, 2, number(m.value) + " " + m.unit, {}, true);
            m_table->set(i, 3, m.key == "boot" ? "–" : "± " + number(m.spreadPercent / 2) + " %", {}, true);
            QString t = "–";
            QColor col = color::muted;
            if (a != b && c != cmp.end()) {
                const QString pct = (c->changePercent > 0 ? "+" : "") + number(c->changePercent) + " %";
                if (c->verdict == Comparison::Noise) t = tx("keine messbare (") + pct + ")";
                else { t = (c->verdict == Comparison::Better ? tx("▲ besser ") : tx("▼ schlechter ")) + pct; col = c->verdict == Comparison::Better ? color::good : color::critical; }
            }
            m_table->set(i, 4, t)->setForeground(col);
        }
        m_table->updateGeometry();
        m_notes->setText(after.notes.join("\n"));
    }
    void run() {
        if (m_busy) { *m_cancel = true; m_state->setText(tx("Wird abgebrochen …")); return; }
        m_busy = true;
        m_cancel = std::make_shared<std::atomic_bool>(false);
        const QString name = m_label->text().trimmed().isEmpty() ? QString(tx("Messung %1")).arg(m_runs.size() + 1) : m_label->text().trimmed();
        m_run->setText(tx("Abbrechen"));
        m_bar->show();
        m_bar->setValue(0);
        QPointer<BenchmarkPage> self(this);
        runAsync(this, [e = &app.benchmark, name, c = m_cancel, self] {
            auto r = e->run(name, *c, [self](int p, const QString& s) {
                QMetaObject::invokeMethod(qApp, [self, p, s] { if (self && self->m_busy) { self->m_bar->setValue(p); self->m_state->setText(s); } });
            });
            if (!r.metrics.isEmpty()) e->save(r);
            return r;
        }, [this](const BenchmarkRun& r) {
            m_busy = false;
            m_bar->hide();
            m_run->setText(tx("Benchmark starten"));
            m_state->setText(r.metrics.isEmpty() ? tx("Abgebrochen, nichts gespeichert.") : tx("„") + r.label + tx("“ gespeichert."));
            m_label->clear();
            load();
        });
    }
    QLineEdit* m_label;
    QPushButton *m_run, *m_del;
    QLabel *m_state, *m_notes;
    QProgressBar* m_bar;
    QComboBox *m_a, *m_b;
    Table* m_table;
    QList<BenchmarkRun> m_runs;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
    bool m_busy = false;
};
} // namespace
Page* createBenchmarkPage(Application& a) { return new BenchmarkPage(a); }
} // namespace titan::ui
