#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/DiskCleaner.h"
#include "titan/platform/WinUtil.h"
#include "titan/ui/Page.h"
#include <QDesktopServices>

namespace titan::ui {
namespace {
class CleanerPage : public Page {
public:
    explicit CleanerPage(Application& a) : Page(a, tx("Datenträgerreiniger"), tx("Räumt deine SSDs und HDDs auf, nachdem du die Übersicht geprüft hast")) {
        titleRow->addWidget(m_scan = button(tx("Analysieren"), "primary"), 0, Qt::AlignTop);
        auto* c = new Card(tx("Alle Laufwerke"));
        c->header->addWidget(m_clean = button(tx("Auswahl löschen …"), "primary"));
        m_clean->hide();
        m_state = label(tx("Starte die Analyse, um zu sehen, was sich entfernen lässt."), "muted", true);
        c->body->addWidget(m_state);
        c->body->addWidget(m_bar = new QProgressBar);
        m_bar->setTextVisible(false);
        m_bar->hide();
        c->body->addWidget(m_sum = label("", nullptr, true));
        m_sum->hide();
        content->addWidget(c);
        m_drives = new QVBoxLayout;
        m_drives->setSpacing(16);
        content->addLayout(m_drives);
        content->addWidget(label(tx("Gelöschte Dateien lassen sich nicht wiederherstellen. Downloads, Dokumente, Bilder, Spiele und Windows-Systemdateien sind ausgeschlossen, ebenso Dateien, die gerade benutzt werden."), "muted", true));
        content->addStretch();
        connect(m_scan, &QPushButton::clicked, this, [this] { scan(); });
        connect(m_clean, &QPushButton::clicked, this, [this] { clean({}); });
        runAsync(this, [] { return readVolumes(); }, [this](const QList<VolumeInfo>& v) { if (m_cats.isEmpty()) show(v); });
    }
    ~CleanerPage() override { *m_cancel = true; }
private:
    struct Drive { QString id; QLabel* sum; QPushButton* clean; };
    void busy(bool on, const QString& text) {
        m_scan->setEnabled(!on);
        m_clean->setEnabled(!on);
        m_bar->setVisible(on);
        m_bar->setRange(0, 0);
        m_state->setText(text);
        for (const auto& b : m_checks) b->setEnabled(!on && b->property("usable").toBool());
        for (const auto& d : m_driveRows) if (d.clean) d.clean->setEnabled(!on);
    }
    void scan(const QString& prefix = {}) {
        busy(true, prefix + tx("Dateien werden gesucht …"));
        m_cancel = std::make_shared<std::atomic_bool>(false);
        runAsync(this, [c = m_cancel] {
            auto cats = DiskCleaner::scan(DiskCleaner::defaultCategories(), *c);
            return std::make_pair(cats, readVolumes());
        }, [this, prefix](const std::pair<QList<CleanCategory>, QList<VolumeInfo>>& r) {
            m_cats = r.first;
            show(r.second);
            busy(false, prefix + tx("Analyse abgeschlossen. Prüfe die Auswahl."));
            m_clean->show();
            m_sum->show();
            sum();
        });
    }
    /// Eine Karte je Laufwerk, nach der Analyse mit den Bereichen darin.
    void show(const QList<VolumeInfo>& volumes) {
        clearLayout(m_drives);
        m_checks.fill(nullptr, m_cats.size());
        m_driveRows.clear();
        for (const auto& v : volumes) {
            if (v.root.size() != 3) continue;
            const QString id = v.root.left(2).toUpper();
            const QString type = !v.rotational ? tx("Laufwerk") : *v.rotational ? "HDD" : "SSD";
            auto* card = new Card(QString("%1 %2").arg(type, id));
            Drive d{id, nullptr, nullptr};
            card->body->addWidget(label(QString(tx("%1 von %2 frei")).arg(formatBytes(double(v.free)), formatBytes(double(v.total))) + (v.label.isEmpty() ? "" : " · " + v.label), "muted", true));
            auto* fill = new QProgressBar;
            fill->setTextVisible(false);
            fill->setRange(0, 1000);
            fill->setValue(v.total ? int((v.total - v.free) * 1000 / v.total) : 0);
            fill->setAccessibleName(id + tx(" belegt"));
            card->body->addWidget(fill);
            for (int i = 0; i < m_cats.size(); ++i) if (m_cats[i].drive == id) card->body->addWidget(row(i));
            if (!m_cats.isEmpty()) {
                auto* foot = new QHBoxLayout;
                foot->addWidget(d.sum = label("", nullptr, true), 1);
                foot->addWidget(d.clean = button(id + tx(" aufräumen …")));
                connect(d.clean, &QPushButton::clicked, this, [this, id] { clean(id); });
                card->body->addLayout(foot);
            }
            m_driveRows << d;
            m_drives->addWidget(card);
        }
        for (int i = 0; i < m_cats.size(); ++i)   // Laufwerk inzwischen getrennt
            if (!m_checks[i]) { m_checks[i] = new QCheckBox(this); m_checks[i]->hide(); }
    }
    QWidget* row(int i) {
        const auto& c = m_cats[i];
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 6, 0, 6);
        h->setSpacing(14);
        auto* box = new QCheckBox;
        const bool usable = c.fileCount > 0 && !c.blocked;
        box->setAccessibleName(QString(tx("%1 auf %2 löschen")).arg(c.name, c.drive));
        box->setEnabled(usable);
        box->setChecked(usable && c.recommended);
        box->setProperty("usable", usable);
        connect(box, &QCheckBox::toggled, this, [this] { sum(); });
        m_checks[i] = box;
        h->addWidget(box, 0, Qt::AlignTop);
        auto* v = new QVBoxLayout;
        v->setSpacing(2);
        v->addWidget(label(c.name));
        v->addWidget(label(c.description + (c.note.isEmpty() ? "" : "\n" + c.note), "muted", true));
        h->addLayout(v, 1);
        auto* size = label(formatBytes(double(c.bytes)) + "\n" + numberLocale().toString(c.fileCount) + (c.fileCount == 1 ? tx(" Datei") : tx(" Dateien")));
        size->setAlignment(Qt::AlignRight | Qt::AlignTop);
        h->addWidget(size, 0, Qt::AlignTop);
        if (!c.recycleBin) {
            auto* files = button(tx("Dateien …"));
            files->setEnabled(c.fileCount > 0);
            connect(files, &QPushButton::clicked, this, [this, i] { details(m_cats[i]); });
            h->addWidget(files, 0, Qt::AlignTop);
        }
        return w;
    }
    void details(const CleanCategory& c) {
        QDialog d(this);
        d.setWindowTitle(c.name);
        d.resize(820, 520);
        auto* v = new QVBoxLayout(&d);
        std::vector<CleanFile> f = c.files;
        const size_t n = std::min<size_t>(f.size(), 500);
        std::partial_sort(f.begin(), f.begin() + ptrdiff_t(n), f.end(), [](const auto& a, const auto& b) { return a.size > b.size; });
        v->addWidget(label(f.size() > n ? QString(tx("Die %1 größten von %2 Dateien")).arg(n).arg(f.size()) : QString(tx("%1 Dateien")).arg(n), "muted"));
        auto* t = new Table({tx("Datei"), tx("Größe")}, 0);
        t->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        t->setRowCount(int(n));
        for (size_t i = 0; i < n; ++i) { t->set(int(i), 0, QDir::toNativeSeparators(f[i].path)); t->set(int(i), 1, formatBytes(double(f[i].size)), {}, true); }
        v->addWidget(t, 1);
        auto* b = button(tx("Schließen"));
        connect(b, &QPushButton::clicked, &d, &QDialog::accept);
        v->addWidget(b, 0, Qt::AlignRight);
        d.exec();
    }
    /// Leeres Laufwerk bedeutet alle.
    QList<CleanCategory> chosen(const QString& drive = {}) const {
        QList<CleanCategory> l;
        for (int i = 0; i < m_cats.size(); ++i) if (m_checks[i]->isChecked() && (drive.isEmpty() || m_cats[i].drive == drive)) l << m_cats[i];
        return l;
    }
    void sum() {
        const auto show = [this](const QString& drive, QLabel* text, QPushButton* b) {
            quint64 n = 0;
            for (const auto& c : chosen(drive)) n += c.bytes;
            text->setText(tx("Ausgewählt: ") + formatBytes(double(n)));
            b->setEnabled(n > 0);
        };
        show({}, m_sum, m_clean);
        for (const auto& d : m_driveRows) if (d.clean) show(d.id, d.sum, d.clean);
    }
    void clean(const QString& drive) {
        const auto l = chosen(drive);
        QString text = tx("Diese Dateien werden endgültig gelöscht:\n");
        for (const auto& c : l) text += QString("\n•  %1 %2: %3 %4, %5").arg(c.drive, c.name, numberLocale().toString(c.fileCount), c.fileCount == 1 ? tx("Datei") : tx("Dateien"), formatBytes(double(c.bytes)));
        if (l.isEmpty() || !confirm(this, tx("Endgültig löschen"), text + tx("\n\nDas lässt sich nicht rückgängig machen."), tx("Endgültig löschen"))) return;
        busy(true, tx("Dateien werden gelöscht …"));
        m_bar->setRange(0, 100);
        QPointer<CleanerPage> self(this);
        runAsync(this, [l, c = m_cancel, self] {
            return DiskCleaner::clean(l, *c, [self](int p) { QMetaObject::invokeMethod(qApp, [self, p] { if (self) self->m_bar->setValue(p); }); });
        }, [this](const CleanResult& r) {
            scan(QString(tx("%1 freigegeben, %2 Dateien gelöscht%3. ")).arg(formatBytes(double(r.bytes))).arg(r.files)
                .arg(r.skipped ? QString(tx(", %1 benutzte oder geschützte Dateien ausgelassen")).arg(r.skipped) : QString()));
        });
    }
    QPushButton *m_scan, *m_clean;
    QLabel *m_state, *m_sum;
    QProgressBar* m_bar;
    QVBoxLayout* m_drives;
    QList<Drive> m_driveRows;
    QList<CleanCategory> m_cats;
    QList<QCheckBox*> m_checks;
    std::shared_ptr<std::atomic_bool> m_cancel = std::make_shared<std::atomic_bool>(false);
};

class StartupPage : public Page {
public:
    explicit StartupPage(Application& a) : Page(a, tx("Autostart"), tx("Programme, die mit Windows starten. Deaktivierte Einträge bleiben erhalten")) {
        auto* refresh = button(tx("Aktualisieren"));
        titleRow->addWidget(refresh, 0, Qt::AlignTop);
        auto* c = new Card(tx("Einträge"));
        c->body->addWidget(m_state = label(tx("Wird gelesen …"), "muted", true));
        c->body->addWidget(m_table = new Table({tx("Programm"), tx("Herausgeber"), tx("Quelle"), tx("Speicherort"), tx("Aktiv")}, 3));
        m_table->setMaxVisibleRows(60);
        m_table->setColumnWidthFixed(0, 230);
        m_table->setColumnWidthFixed(1, 170);
        m_table->setColumnWidthFixed(4, 76);
        content->addWidget(c);
        content->addWidget(label(tx("TITAN BOOST nutzt dieselben Schalter wie der Task-Manager. Einträge werden nie gelöscht, Sicherheits- und Anti-Cheat-Programme nicht abgeschaltet."), "muted", true));
        content->addStretch();
        connect(refresh, &QPushButton::clicked, this, [this] { load(); });
    }
    void activated() override { load(); }
private:
    void load() {
        runAsync(this, [s = &app.startup] { return s->items(); }, [this](QList<StartupItem> l) {
            std::stable_sort(l.begin(), l.end(), [](const auto& a, const auto& b) { return a.enabled > b.enabled; });
            const int on = int(std::count_if(l.begin(), l.end(), [](const auto& i) { return i.enabled; }));
            m_state->setText(QString(tx("%1 von %2 Einträgen aktiv")).arg(on).arg(l.size()));
            m_table->clearContents();
            m_table->setRowCount(int(l.size()));
            for (int i = 0; i < l.size(); ++i) {
                const auto& s = l[i];
                m_table->set(i, 0, s.name)->setToolTip(s.command);
                m_table->set(i, 1, s.publisher.isEmpty() ? tx("unbekannt") : s.publisher);
                m_table->set(i, 2, s.source == StartupItem::RegistryRun ? "Registry" : s.source == StartupItem::StartupFolder ? tx("Startordner") : tx("Aufgabe"))->setToolTip(s.location);
                m_table->set(i, 3, s.path)->setToolTip(s.path + "\n" + s.location);
                auto* w = new QWidget;
                auto* h = new QHBoxLayout(w);
                h->setContentsMargins(8, 0, 8, 0);
                auto* t = new Toggle(s.name + tx(" beim Start ausführen"));
                t->setSilently(s.enabled);
                if (!s.protectReason.isEmpty() && s.enabled) { t->setEnabled(false); t->setToolTip(tx(s.protectReason) + tx(" bleibt aktiv")); }
                connect(t, &Toggle::toggled, this, [this, s, t](bool to) {
                    if (!confirm(this, to ? tx("Autostart aktivieren") : tx("Autostart deaktivieren"), to ? QString(tx("„%1“ wieder mit Windows starten?")).arg(s.name)
                            : QString(tx("„%1“ nicht mehr automatisch mit Windows starten?\n\nDas Programm bleibt installiert. Funktionen wie automatische Updates oder Synchronisierung laufen erst, wenn du es selbst öffnest.")).arg(s.name), to ? tx("Aktivieren") : tx("Deaktivieren"))) { t->setSilently(!to); return; }
                    report(app.startup.setEnabled(s, to, BackupManager::newSession()));
                    load();
                });
                h->addWidget(t);
                h->addStretch();
                m_table->setCellWidget(i, 4, w);
            }
            m_table->updateGeometry();
        });
    }
    QLabel* m_state;
    Table* m_table;
};
} // namespace
Page* createCleanerPage(Application& a) { return new CleanerPage(a); }
Page* createStartupPage(Application& a) { return new StartupPage(a); }
} // namespace titan::ui
