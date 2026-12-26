#include "titan/core/Async.h"
#include "titan/platform/PowerManager.h"
#include "titan/ui/Page.h"

namespace titan::ui {
namespace {
QWidget* option(const QString& title, const QString& detail, QWidget* control) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 4, 0, 4);
    h->setSpacing(16);
    auto* v = new QVBoxLayout;
    v->setSpacing(2);
    v->addWidget(label(title, nullptr, true));
    v->addWidget(label(detail, "muted", true));
    h->addLayout(v, 1);
    h->addWidget(control);
    return w;
}

class BackgroundDialog : public QDialog {
public:
    BackgroundDialog(QWidget* parent, const QStringList& chosen) : QDialog(parent) {
        setWindowTitle("Hintergrundprogramme");
        resize(560, 520);
        auto* v = new QVBoxLayout(this);
        v->addWidget(label("Diese Programme laufen beim Spielen mit niedrigerer Priorität weiter. Sie werden nicht beendet.", "muted", true));
        m_list = new QListWidget;
        v->addWidget(m_list);
        auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        b->button(QDialogButtonBox::Ok)->setText("Übernehmen");
        b->button(QDialogButtonBox::Cancel)->setText("Abbrechen");
        connect(b, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(b, &QDialogButtonBox::rejected, this, &QDialog::reject);
        v->addWidget(b);
        for (const auto& c : chosen) add(c, c, true);
        runAsync(this, [] { return win::ProcessSampler().sample(); }, [this, chosen](const QList<win::ProcessInfo>& all) {
            QMap<QString, QString> names;
            for (const auto& p : all) if (!p.isProtected && !chosen.contains(p.name.toLower())) names[p.name.toLower()] = p.description;
            for (auto i = names.cbegin(); i != names.cend(); ++i) add(i.key(), i.value().isEmpty() ? i.key() : i.value() + "  (" + i.key() + ")", false);
        });
    }
    QStringList chosen() const {
        QStringList l;
        for (int i = 0; i < m_list->count(); ++i) if (m_list->item(i)->checkState() == Qt::Checked) l << m_list->item(i)->data(Qt::UserRole).toString();
        return l;
    }
private:
    void add(const QString& exe, const QString& text, bool on) {
        auto* i = new QListWidgetItem(text, m_list);
        i->setData(Qt::UserRole, exe);
        i->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    }
    QListWidget* m_list;
};

class GamingPage : public Page {
public:
    explicit GamingPage(Application& a) : Page(a, "Gaming Booster", "Erkennt laufende Spiele, optimiert für die Spielzeit und setzt danach alles zurück") {
        auto* status = new Card;
        auto* h = new QHBoxLayout;
        auto* v = new QVBoxLayout;
        v->addWidget(m_title = label("Kein Spiel aktiv", "big", true));
        v->addWidget(m_detail = label("", "muted", true));
        h->addLayout(v, 1);
        h->addWidget(m_boost = button("Boost starten", "primary"));
        status->body->addLayout(h);
        content->addWidget(status);
        connect(m_boost, &QPushButton::clicked, this, [this] { if (app.gaming.boosted()) app.gaming.endBoost(); else emit navigate("gameboost!"); });

        auto* opt = new Card("Optimierungen während des Spielens");
        auto* automatic = m_auto = new Toggle("Automatisch starten");
        connect(automatic, &Toggle::toggled, this, [this](bool on) {
            app.settings.setAutoGameBoost(on);
            app.settings.setAutoBoostAsked(true);
            if (on && !app.gaming.configured()) app.gaming.useRecommended();   // sonst haette der Boost keine Wirkung
            refresh();
        });
        opt->body->addWidget(option("Automatisch starten", "Aktiviert den Boost, sobald ein Spiel aus der Liste läuft. Ist unten nichts gewählt, werden Höchstleistung und Spielpriorität eingeschaltet", automatic));
        m_plan = new QComboBox;
        m_plan->setMinimumWidth(230);
        opt->body->addWidget(option("Energieprofil", "Gilt nur, solange das Spiel läuft. Im Akkubetrieb bleibt das Profil unverändert", m_plan));
        connect(m_plan, &QComboBox::activated, this, [this] { app.settings.setGamingPowerPlan(m_plan->currentData().toString()); });
        auto* prio = m_prio = new Toggle("Spielpriorität leicht erhöhen");
        connect(prio, &Toggle::toggled, this, [this](bool on) { app.settings.setRaiseGamePriority(on); });
        opt->body->addWidget(option("Spielpriorität leicht erhöhen", "Setzt die Windows-Priorität auf „Höher als normal“. Entfällt automatisch, sobald ein Anti-Cheat läuft", prio));
        m_bg = button("Auswählen …");
        opt->body->addWidget(option("Hintergrundprogramme zurückstellen", "Gewählte Programme laufen mit niedrigerer Priorität weiter", m_bg));
        connect(m_bg, &QPushButton::clicked, this, [this] {
            BackgroundDialog d(this, app.settings.backgroundPrograms());
            if (d.exec() == QDialog::Accepted) { app.settings.setBackgroundPrograms(d.chosen()); refresh(); }
        });
        content->addWidget(opt);

        auto* lib = new Card("Spiele");
        auto* add = button("Spiel hinzufügen …");
        auto* scan = button("Neu einlesen");
        m_remove = button("Entfernen");
        m_remove->setEnabled(false);
        lib->header->addWidget(m_remove);
        lib->header->addWidget(scan);
        lib->header->addWidget(add);
        m_search = new QLineEdit;
        m_search->setPlaceholderText("Spiele suchen, z. B. Rocket League oder Epic");
        m_search->setAccessibleName("Spiele suchen");
        m_search->setClearButtonEnabled(true);
        lib->body->addWidget(m_search);
        lib->body->addWidget(m_count = label("", "muted"));
        connect(m_search, &QLineEdit::textChanged, this, [this] { m_table->clearSelection(); m_table->setCurrentItem(nullptr); filter(); });
        m_table = new Table({"Spiel", "Quelle", "Ordner", "Auto-Boost"}, 2);
        m_table->setMaxVisibleRows(12);
        m_table->setColumnWidthFixed(3, 100);
        lib->body->addWidget(m_table);
        m_empty = label("Keine Spiele gefunden. Füge die EXE-Datei eines Spiels von Hand hinzu.", "muted", true);
        lib->body->addWidget(m_empty);
        content->addWidget(lib);
        content->addWidget(label("Der Booster greift nicht in Spiele oder Anti-Cheat ein: keine DLL-Injection, keine Speicherzugriffe, keine erzwungenen Prozessabbrüche.", "muted", true));
        content->addStretch();
        connect(scan, &QPushButton::clicked, &app.gaming, &GamingOptimizer::refreshLibrary);
        connect(add, &QPushButton::clicked, this, [this] {
            const QString f = QFileDialog::getOpenFileName(this, "Spiel auswählen", {}, "Programme (*.exe)");
            if (f.isEmpty()) return;
            bool ok = false;
            const QString name = QInputDialog::getText(this, "Spiel hinzufügen", "Name", QLineEdit::Normal, QFileInfo(f).completeBaseName(), &ok);
            if (ok && report(app.library.addManual(name, f))) app.gaming.refreshLibrary();
        });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
            const auto* i = m_table->currentRow() >= 0 ? m_table->item(m_table->currentRow(), 0) : nullptr;
            m_remove->setEnabled(i && i->data(Qt::UserRole).toString().startsWith("manual:"));
        });
        connect(m_remove, &QPushButton::clicked, this, [this] {
            const auto* i = m_table->item(m_table->currentRow(), 0);
            if (!i || !confirm(this, "Spiel entfernen", "„" + i->text() + "“ aus der Liste entfernen? Das Spiel selbst bleibt installiert.", "Entfernen")) return;
            app.library.removeManual(i->data(Qt::UserRole).toString());
            app.gaming.refreshLibrary();
        });
        connect(&app.gaming, &GamingOptimizer::libraryChanged, this, [this] { fillGames(); });
        connect(&app.gaming, &GamingOptimizer::gameStarted, this, [this] { refresh(); });
        connect(&app.gaming, &GamingOptimizer::gameEnded, this, [this] { refresh(); });
        connect(&app.gaming, &GamingOptimizer::boostChanged, this, [this] { refresh(); });
        fillGames();
    }
    void activated() override {
        refresh();
        runAsync(this, [] { return win::powerPlans(); }, [this](const QList<win::PowerPlan>& plans) {
            const QSignalBlocker b(m_plan);
            m_plan->clear();
            m_plan->addItem("Nicht ändern", "");
            for (const auto& p : plans) m_plan->addItem(p.name, p.guid);
            m_plan->setCurrentIndex(std::max(0, m_plan->findData(app.settings.gamingPowerPlan())));
        });
    }
private:
    void refresh() {
        const auto& g = app.gaming;
        m_title->setText(g.gameRunning() ? g.currentGame().name : "Kein Spiel aktiv");
        QString d;
        if (g.boosted()) d = g.boostLog().join("\n");
        else if (g.gameRunning()) d = "Das Spiel läuft ohne Boost.";
        else d = (g.boostLog().isEmpty() ? QString() : g.boostLog().join("\n") + "\n") + (app.settings.autoGameBoost() ? "Der Boost startet automatisch mit dem nächsten Spiel." : "Starte ein Spiel aus der Liste, es wird automatisch erkannt.");
        m_detail->setText(d);
        m_boost->setText(g.boosted() ? "Boost beenden" : "Boost starten");
        m_boost->setEnabled(g.gameRunning());
        m_auto->setSilently(app.settings.autoGameBoost());
        m_prio->setSilently(app.settings.raiseGamePriority());
        if (m_plan->count()) m_plan->setCurrentIndex(std::max(0, m_plan->findData(app.settings.gamingPowerPlan())));
        const auto n = app.settings.backgroundPrograms().size();
        m_bg->setText(n ? QString("%1 ausgewählt …").arg(n) : "Auswählen …");
    }
    void fillGames() {
        const auto& games = app.gaming.games();
        m_table->clearContents();
        m_table->setRowCount(int(games.size()));
        for (int i = 0; i < games.size(); ++i) {
            const auto& g = games[i];
            m_table->set(i, 0, g.name, g.id);
            m_table->set(i, 1, g.launcher);
            m_table->set(i, 2, QDir::toNativeSeparators(g.directory));
            auto* w = new QWidget;
            auto* h = new QHBoxLayout(w);
            h->setContentsMargins(8, 0, 8, 0);
            auto* t = new Toggle("Auto-Boost für " + g.name);
            t->setSilently(app.settings.gameEnabled(g.id));
            connect(t, &Toggle::toggled, this, [this, id = g.id](bool on) { app.settings.setGameEnabled(id, on); });
            h->addWidget(t);
            h->addStretch();
            m_table->setCellWidget(i, 3, w);
        }
        m_table->updateGeometry();
        filter();
    }
    void filter() {
        const auto& games = app.gaming.games();
        const QString q = m_search->text().trimmed();
        int hits = 0;
        for (int i = 0; i < games.size() && i < m_table->rowCount(); ++i) {
            const bool hit = GameLibrary::matches(games[i], q);
            m_table->setRowHidden(i, !hit);
            hits += hit;
        }
        m_search->setVisible(!games.isEmpty());
        m_count->setVisible(!games.isEmpty());
        m_count->setText(q.isEmpty() ? QString("%1 Spiele").arg(games.size()) : QString("%1 von %2 Spielen").arg(hits).arg(games.size()));
        m_table->setVisible(hits > 0);
        m_empty->setVisible(!hits);
        m_empty->setText(games.isEmpty() ? "Keine Spiele gefunden. Füge die EXE-Datei eines Spiels von Hand hinzu."
                                         : "Kein Spiel passt zu „" + q + "“. Fehlt es, füge seine EXE-Datei von Hand hinzu.");
    }
    QLabel *m_title, *m_detail, *m_empty, *m_count;
    QLineEdit* m_search;
    QPushButton *m_boost, *m_bg, *m_remove;
    QComboBox* m_plan;
    Toggle *m_auto, *m_prio;
    Table* m_table;
};
} // namespace
Page* createGamingPage(Application& a) { return new GamingPage(a); }
} // namespace titan::ui
