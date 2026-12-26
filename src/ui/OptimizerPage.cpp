#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/PowerManager.h"
#include "titan/ui/Page.h"
#include <QDesktopServices>

namespace titan::ui {
namespace {
class BoostPage : public Page {
public:
    explicit BoostPage(Application& a) : Page(a, tx("PC-Boost"), tx("Analysieren, Bericht lesen, Änderungen auswählen")) {
        auto* top = new Card;
        top->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        auto* h = new QHBoxLayout;
        h->setSpacing(28);
        h->addWidget(m_button = new BoostButton);
        auto* v = new QVBoxLayout;
        v->addStretch();
        v->addWidget(m_head = label(tx("Bereit zur Analyse"), "big", true));
        v->addWidget(m_step = label(tx("Die Analyse dauert wenige Sekunden und ändert nichts."), "muted", true));
        v->addStretch();
        h->addLayout(v, 1);
        top->body->addLayout(h);
        content->addWidget(top);
        m_report = new Card(tx("Bericht"));
        m_rows = new QVBoxLayout;
        m_report->body->addLayout(m_rows);
        auto* foot = new QHBoxLayout;
        foot->addWidget(m_note = label("", "muted", true), 1);
        foot->addWidget(m_apply = button(tx("Auswahl anwenden …"), "primary"));
        m_report->body->addLayout(foot);
        m_report->hide();
        content->addWidget(m_report);
        content->addStretch();
        connect(m_button, &QAbstractButton::clicked, this, [this] { analyze(); });
        connect(m_apply, &QPushButton::clicked, this, [this] { apply(); });
    }
    void analyze() {
        if (m_busy) return;
        m_busy = true;
        m_report->hide();
        m_head->setText(tx("Analyse läuft"));
        m_button->setBusy(true, 0);
        QPointer<BoostPage> self(this);
        runAsync(this, [engine = &app.engine, self] {
            return engine->analyze([self](int pct, const QString& step) {
                QMetaObject::invokeMethod(qApp, [self, pct, step] { if (self && self->m_busy) { self->m_button->setBusy(true, pct); self->m_step->setText(step); } });
            });
        }, [this](const BoostReport& r) { m_busy = false; m_button->setBusy(false); show(r); });
    }
private:
    void show(const BoostReport& r) {
        clearLayout(m_rows);
        m_checks.clear();
        int suggestions = 0;
        for (const auto& f : r.findings) {
            const auto [icon, c] = f.severity == Finding::Good ? std::pair{glyph::ok, color::good} : f.severity == Finding::Info ? std::pair{glyph::info, color::muted}
                : f.severity == Finding::Suggestion ? std::pair{glyph::tip, color::cpu} : std::pair{glyph::warn, color::warning};
            suggestions += f.severity >= Finding::Suggestion;
            auto* row = new InfoRow(icon, c, f.title, f.detail);
            if (f.change) {
                auto* box = new QCheckBox(tx("Anwenden"));
                box->setAccessibleName(f.change->description + tx(" anwenden"));
                box->setChecked(f.preselected);
                connect(box, &QCheckBox::toggled, this, [this] { updateApply(); });
                m_checks << qMakePair(box, *f.change);
                row->row->addWidget(box);
            } else if (!f.page.isEmpty()) {
                auto* go = button(tx("Ansehen"));
                connect(go, &QPushButton::clicked, this, [this, p = f.page] { emit navigate(p); });
                row->row->addWidget(go);
            }
            m_rows->addWidget(row);
        }
        m_head->setText(suggestions ? QString(tx("%1 Hinweise gefunden")).arg(suggestions) : tx("Alles in Ordnung"));
        m_step->setText(QString(tx("%1 Prozesse, %2 Autostart-Einträge und temporäre Dateien geprüft.")).arg(r.processes).arg(r.startupItems));
        m_report->show();
        updateApply();
    }
    void updateApply() {
        const auto n = std::count_if(m_checks.begin(), m_checks.end(), [](const auto& c) { return c.first->isChecked(); });
        m_apply->setEnabled(n > 0);
        m_apply->setVisible(!m_checks.isEmpty());
        m_note->setText(m_checks.isEmpty() ? tx("Es gibt keine Änderungen, die der Boost sicher vornehmen kann.") : tx("Jede Änderung wird vorher gesichert und lässt sich zurücksetzen."));
    }
    void apply() {
        QList<ChangeRequest> list;
        QString text = tx("TITAN BOOST nimmt diese Änderungen vor:\n");
        for (const auto& [box, c] : m_checks) if (box->isChecked()) { list << c; text += "\n•  " + c.description; }
        if (list.isEmpty() || !confirm(this, tx("Änderungen anwenden"), text + tx("\n\nDu kannst sie unter „Wiederherstellung“ einzeln oder gemeinsam rückgängig machen."), tx("Anwenden"))) return;
        m_apply->setEnabled(false);
        runAsync(this, [engine = &app.engine, list] { return engine->apply(list); }, [this](const OptimizationEngine::Outcome& o) {
            clearLayout(m_rows);
            m_checks.clear();
            m_head->setText(QString(tx("%1 Änderungen angewendet")).arg(o.applied));
            m_step->setText(tx("Wie stark sich das auswirkt, zeigt dir der Benchmark im Vergleich."));
            for (const auto& l : o.lines) m_rows->addWidget(label(l, nullptr, true));
            if (o.applied) {
                auto* undo = button(tx("Alle rückgängig machen"));
                connect(undo, &QPushButton::clicked, this, [this, s = o.session, undo] {
                    const auto r = app.backup.revertSession(s);
                    undo->setEnabled(false);
                    m_head->setText(r.problems.isEmpty() ? tx("Änderungen zurückgesetzt") : tx("Nicht alles zurückgesetzt"));
                    m_step->setText(r.problems.join("\n"));
                });
                m_rows->addWidget(undo);
            }
            m_apply->hide();
            m_note->clear();
        });
    }
    BoostButton* m_button;
    QLabel *m_head, *m_step, *m_note;
    Card* m_report;
    QVBoxLayout* m_rows;
    QPushButton* m_apply;
    QList<QPair<QCheckBox*, ChangeRequest>> m_checks;
    bool m_busy = false;
};

class WindowsPage : public Page {
public:
    explicit WindowsPage(Application& a) : Page(a, tx("Windows-Optimierung"), tx("Energieprofil und Spielmodus")) {
        auto* grid = new CardGrid(420, 2);
        auto* power = new Card(tx("Energieprofil"));
        power->body->addWidget(label(tx("Höhere Leistungsprofile halten den Takt länger oben, brauchen mehr Strom und erzeugen mehr Wärme."), "muted", true));
        m_plans = new QVBoxLayout;
        power->body->addLayout(m_plans);
        power->body->addStretch();
        grid->add(power);
        auto* mode = new Card(tx("Windows-Spielmodus"));
        mode->header->addWidget(m_mode = new Toggle(tx("Windows-Spielmodus")));
        mode->body->addWidget(label(tx("Gibt Spielen Vorrang vor Hintergrundaufgaben und unterdrückt Treiberinstallationen beim Spielen."), "muted", true));
        auto* open = button(tx("In Windows-Einstellungen öffnen"), "link");
        connect(open, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl("ms-settings:gaming-gamemode")); });
        mode->body->addWidget(open);
        for (auto [t, p] : {std::pair{tx("Autostart-Manager"), "startup"}, std::pair{tx("Speicherplatz"), "storage"}, std::pair{tx("Temporäre Dateien"), "cleaner"}, std::pair{tx("Hintergrundanwendungen"), "cpu"}, std::pair{tx("Systeminformationen"), "dashboard"}}) {
            auto* b = button(QString(t) + "  →", "link");
            connect(b, &QPushButton::clicked, this, [this, id = QString(p)] { emit navigate(id); });
            mode->body->addWidget(b);
        }
        mode->body->addStretch();
        grid->add(mode);
        content->addWidget(grid);
        connect(m_mode, &Toggle::toggled, this, [this](bool on) { report(app.backup.apply(gameModeRequest(on, BackupManager::newSession())).result); refresh(); });

        content->addStretch();
    }
    void activated() override { refresh(); }
private:
    void refresh() {
        m_mode->setSilently(readGameMode().enabled);
        clearLayout(m_plans);
        for (const auto& p : win::powerPlans()) {
            auto* r = new QRadioButton(p.name);
            r->setChecked(p.active);
            connect(r, &QRadioButton::clicked, this, [this, p] {
                if (p.active) return;
                if (confirm(this, tx("Energieprofil ändern"), tx("Energieprofil „") + p.name + tx("“ aktivieren?\n\nDas bisherige Profil wird gesichert."), tx("Aktivieren")))
                    report(app.backup.apply({BackupManager::newSession(), "Windows", "powerplan", "active", tx("Energieprofil auf „") + p.name + tx("“ gestellt"), PowerPlanHandler::plan(p.guid), false}).result);
                refresh();
            });
            m_plans->addWidget(r);
        }
    }
    QVBoxLayout* m_plans;
    Toggle* m_mode;
};
} // namespace
Page* createBoostPage(Application& a) { return new BoostPage(a); }
Page* createWindowsPage(Application& a) { return new WindowsPage(a); }
void startBoost(Page* p) { if (auto* b = dynamic_cast<BoostPage*>(p)) b->analyze(); }
} // namespace titan::ui
