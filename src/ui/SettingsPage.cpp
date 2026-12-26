#include "titan/core/Logger.h"
#include "titan/platform/PowerManager.h"
#include "titan/ui/Page.h"
#include <QDesktopServices>

namespace titan::ui {
namespace {
QString describe(const ChangeRecord& r, const QJsonObject& v) {
    if (r.kind == "powerplan") {
        for (const auto& p : win::powerPlans()) if (p.guid == v["guid"].toString()) return p.name;
        return v["guid"].toString();
    }
    if (r.kind == "task") return v["enabled"].toBool() ? "aktiviert" : "deaktiviert";
    if (r.kind == "priority") switch (v["class"].toInt()) {
        case 0x20: return "Normal"; case 0x40: return "Niedrig"; case 0x80: return "Hoch"; case 0x4000: return "Niedriger als normal"; case 0x8000: return "Höher als normal"; default: return "Andere"; }
    if (v["absent"].toBool()) return "Windows-Standard";
    const QByteArray d = QByteArray::fromBase64(v["data"].toString().toLatin1());
    if (r.target.contains("StartupApproved")) return StartupManager::approvedMeansEnabled(d) ? "aktiviert" : "deaktiviert";
    if (v["type"].toInt() == 4 && d.size() == 4) return d[0] ? "ein" : "aus";
    if (v["type"].toInt() == 1) return QString::fromUtf16(reinterpret_cast<const char16_t*>(d.constData()), d.size() / 2 - 1);
    return QString::fromLatin1(d.toHex());
}

class RestorePage : public Page {
public:
    explicit RestorePage(Application& a) : Page(a, "Wiederherstellung", "Jede Änderung von TITAN BOOST mit ursprünglichem und neuem Wert") {
        auto* c = new Card("Änderungen");
        m_one = button("Auswahl zurücksetzen");
        m_session = button("Ganze Sitzung zurücksetzen");
        m_all = button("Alles zurücksetzen …", "primary");
        c->header->addWidget(m_one);
        c->header->addWidget(m_session);
        c->header->addWidget(m_all);
        c->body->addWidget(m_state = label("", "muted", true));
        c->body->addWidget(m_table = new Table({"Änderung", "Modul", "Zeitpunkt", "Vorher", "Neu", "Status"}, 0));
        m_table->setMaxVisibleRows(40);
        content->addWidget(c);
        content->addWidget(label("Die Sicherungen bleiben nach einem Neustart erhalten. Änderungen für die Dauer eines Spiels setzt TITAN BOOST von selbst zurück, nach einem Absturz beim nächsten Start.", "muted", true));
        content->addStretch();
        connect(&app.backup, &BackupManager::changed, this, [this] { load(); });
        connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { buttons(); });
        connect(m_one, &QPushButton::clicked, this, [this] {
            const auto r = m_list[m_table->currentRow()];
            const Result res = app.backup.revert(r.id);
            if (res.code == Result::Code::Conflict) {
                if (confirm(this, "Wert wurde anderweitig geändert", QString("%1\n\nDer aktuelle Wert stammt nicht von TITAN BOOST. Trotzdem auf „%2“ zurücksetzen?").arg(r.description, describe(r, r.oldValue)), "Trotzdem zurücksetzen"))
                    report(app.backup.revert(r.id, true));
            } else report(res);
        });
        connect(m_session, &QPushButton::clicked, this, [this] { summary(app.backup.revertSession(m_list[m_table->currentRow()].session)); });
        connect(m_all, &QPushButton::clicked, this, [this] {
            if (!confirm(this, "Alles zurücksetzen", "Alle aktiven Änderungen von TITAN BOOST auf die ursprünglichen Werte zurücksetzen?", "Zurücksetzen")) return;
            BackupManager::Summary sum;
            QStringList done;
            for (const auto& r : app.backup.active()) {
                if (done.contains(r.session)) continue;
                done << r.session;
                const auto s = app.backup.revertSession(r.session);
                sum.reverted += s.reverted;
                sum.problems += s.problems;
            }
            summary(sum);
        });
    }
    void activated() override { load(); }
private:
    void summary(const BackupManager::Summary& s) {
        if (!s.problems.isEmpty()) notify(this, "Nicht alles zurückgesetzt", QString("%1 zurückgesetzt. Offen:\n\n").arg(s.reverted) + s.problems.join("\n"));
    }
    void load() {
        m_list = app.backup.history(200);
        const auto n = std::count_if(m_list.begin(), m_list.end(), [](const auto& r) { return r.state <= ChangeRecord::Applied; });
        m_state->setText(m_list.isEmpty() ? "TITAN BOOST hat noch nichts geändert." : QString("%1 aktive Änderungen").arg(n));
        m_table->setVisible(!m_list.isEmpty());
        m_all->setEnabled(n > 0);
        m_table->setRowCount(int(m_list.size()));
        static const char* state[] = {"unterbrochen", "aktiv", "zurückgesetzt", "nicht ausgeführt", "erledigt"};
        for (int i = 0; i < m_list.size(); ++i) {
            const auto& r = m_list[i];
            m_table->set(i, 0, r.description);
            m_table->set(i, 1, r.module);
            m_table->set(i, 2, r.created.toString("dd.MM.yy HH:mm"));
            m_table->set(i, 3, describe(r, r.oldValue));
            m_table->set(i, 4, describe(r, r.newValue));
            auto* s = m_table->set(i, 5, QString(state[r.state]) + (r.temporary && r.state == ChangeRecord::Applied ? ", vorübergehend" : ""));
            s->setForeground(r.state == ChangeRecord::Applied ? color::text : color::muted);
            s->setToolTip(r.note);
        }
        m_table->updateGeometry();
        buttons();
    }
    void buttons() {
        const int r = m_table->selectedItems().isEmpty() ? -1 : m_table->currentRow();
        const bool on = r >= 0 && r < m_list.size() && m_list[r].state <= ChangeRecord::Applied;
        m_one->setEnabled(on);
        m_session->setEnabled(r >= 0 && r < m_list.size() && std::any_of(m_list.begin(), m_list.end(), [&](const auto& x) { return x.session == m_list[r].session && x.state <= ChangeRecord::Applied; }));
    }
    QPushButton *m_one, *m_session, *m_all;
    QLabel* m_state;
    Table* m_table;
    QList<ChangeRecord> m_list;
};

class SettingsPage : public Page {
public:
    explicit SettingsPage(Application& a) : Page(a, "Einstellungen", "Verhalten von TITAN BOOST") {
        auto* c = new Card("Allgemein");
        const auto row = [&](const QString& t, const QString& d, QWidget* w) {
            auto* h = new QHBoxLayout;
            auto* v = new QVBoxLayout;
            v->setSpacing(2);
            v->addWidget(label(t));
            v->addWidget(label(d, "muted", true));
            h->addLayout(v, 1);
            h->addWidget(w);
            c->body->addLayout(h);
        };
        m_auto = new Toggle("Mit Windows starten");
        row("Mit Windows starten", "Öffnet TITAN BOOST im Infobereich, damit Spiele automatisch erkannt werden", m_auto);
        connect(m_auto, &Toggle::toggled, this, [this](bool on) { report(app.setAutostart(on)); m_auto->setSilently(app.autostart()); });
        auto* tray = new Toggle("Beim Schließen im Infobereich weiterlaufen");
        tray->setSilently(app.settings.minimizeToTray());
        connect(tray, &Toggle::toggled, this, [this](bool on) { app.settings.setMinimizeToTray(on); });
        row("Beim Schließen im Infobereich weiterlaufen", "Nötig, wenn der Gaming Booster bei geschlossenem Fenster arbeiten soll", tray);
        auto* iv = new QComboBox;
        for (auto [t, ms] : {std::pair{"0,5 Sekunden", 500}, std::pair{"1 Sekunde", 1000}, std::pair{"2 Sekunden", 2000}, std::pair{"5 Sekunden", 5000}}) iv->addItem(t, ms);
        iv->setCurrentIndex(std::max(0, iv->findData(app.settings.updateIntervalMs())));
        iv->setAccessibleName("Messintervall");
        connect(iv, &QComboBox::activated, this, [this, iv] { app.settings.setUpdateIntervalMs(iv->currentData().toInt()); app.monitor.setInterval(iv->currentData().toInt()); });
        row("Messintervall", "Kürzere Abstände zeigen mehr Details und kosten etwas mehr Rechenzeit", iv);
        if (app.updater.configured()) {
            auto* upd = new Toggle("Automatisch nach Updates suchen");
            upd->setSilently(app.settings.checkUpdates());
            connect(upd, &Toggle::toggled, this, [this](bool on) { app.settings.setCheckUpdates(on); app.updater.setAutomatic(on); });
            row("Automatisch nach Updates suchen", "Fragt beim Start und alle 6 Stunden bei GitHub nach. Installiert wird erst, wenn du zustimmst", upd);
        }
        content->addWidget(c);
        auto* i = new Card("Über TITAN BOOST");
        i->body->addWidget(label(QString("Version %1 · Qt %2 (LGPL v3)").arg(TITAN_VERSION, qVersion())));
        i->body->addWidget(label("Alle Messwerte und Sicherungen bleiben auf diesem PC. TITAN BOOST sendet keine Daten, abgesehen von Netzwerktests, die du selbst startest, und der abschaltbaren Update-Abfrage bei GitHub.", "muted", true));
        if (app.updater.configured()) {
            auto* line = new QHBoxLayout;
            auto* now = button("Nach Updates suchen");
            auto* state = label("", "muted", true);
            line->addWidget(now);
            line->addWidget(state, 1);
            i->body->addLayout(line);
            connect(now, &QPushButton::clicked, &app.updater, &Updater::check);
            const auto show = [this, now, state] {
                const auto& u = app.updater;
                now->setEnabled(u.state() != Updater::Checking && u.state() != Updater::Downloading && u.state() != Updater::Installing);
                state->setText(u.state() == Updater::Checking ? "Suche läuft …" : u.state() == Updater::UpToDate ? "Du hast die neueste Version."
                    : u.state() == Updater::Failed ? u.message() : u.available() ? "Version " + u.available()->version + " ist da. Klicke oben auf „Neues Update“." : QString());
            };
            connect(&app.updater, &Updater::changed, this, show);
            show();
        }
        auto* open = button("Datenordner öffnen");
        connect(open, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(app.dataDir)); });
        auto* news = button("Was ist neu?");
        connect(news, &QPushButton::clicked, this, [this] { emit navigate("news!"); });
        auto* more = new QHBoxLayout;
        more->addWidget(news);
        more->addWidget(open);
        more->addStretch();
        i->body->addLayout(more);
        content->addWidget(i);
        content->addStretch();
    }
    void activated() override { m_auto->setSilently(app.autostart()); }
private:
    Toggle* m_auto;
};
} // namespace
Page* createRestorePage(Application& a) { return new RestorePage(a); }
Page* createSettingsPage(Application& a) { return new SettingsPage(a); }
} // namespace titan::ui
