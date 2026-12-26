#include "titan/core/Language.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/StorageTree.h"
#include "titan/ui/Page.h"
#include "titan/ui/StorageModel.h"
#include <QtWidgets>

namespace titan::ui {
namespace {
class ShareDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override {
        QStyledItemDelegate::paint(p, o, i);
        const double v = std::clamp(i.data(TreeModel::ShareRole).toDouble(), 0.0, 1.0);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        const QRectF bar(o.rect.left() + 8, o.rect.center().y() - 3, o.rect.width() - 76, 7);
        p->setBrush(color::track);
        p->drawRoundedRect(bar, 3.5, 3.5);
        if (v > 0.002) {
            p->setBrush(color::cpu);
            p->drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(4.0, bar.width() * v), bar.height()), 3.5, 3.5);
        }
        p->setPen(color::text);
        p->drawText(QRect(o.rect.right() - 62, o.rect.top(), 56, o.rect.height()), Qt::AlignRight | Qt::AlignVCenter, formatNumber(v * 100, 1) + " %");
        p->restore();
    }
};

class StoragePage : public Page {
public:
    explicit StoragePage(Application& a) : Page(a, tx("Speicher"), tx("Zeigt, was deine Laufwerke füllt, und räumt es gezielt weg")) {
        auto* pick = new Card(tx("Was soll gemessen werden?"));
        m_drives = new QHBoxLayout;
        m_drives->setSpacing(10);
        auto* row = new QHBoxLayout;
        row->addLayout(m_drives);
        row->addWidget(m_folder = button(tx("Ordner wählen …")));
        row->addWidget(m_cancelBtn = button(tx("Abbrechen")));
        m_cancelBtn->hide();
        row->addStretch();
        pick->body->addLayout(row);
        m_state = label(tx("Wähle ein Laufwerk. Beim Messen wird nichts verändert."), "muted", true);
        pick->body->addWidget(m_state);
        pick->body->addWidget(m_bar = new QProgressBar);
        m_bar->setTextVisible(false);
        m_bar->hide();
        pick->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
        content->addWidget(pick);

        m_card = new Card;
        auto* tabs = new QButtonGroup(this);
        for (const QString& t : {tx("Ordner"), tx("Größte Dateien"), tx("Dateitypen")}) {
            auto* b = button(t);
            b->setCheckable(true);
            tabs->addButton(b, tabs->buttons().size());
            m_card->header->addWidget(b);
        }
        tabs->button(0)->setChecked(true);
        m_card->header->addStretch();
        m_views = new QStackedWidget;
        m_tree = new QTreeView;
        m_tree->setModel(m_model = new TreeModel(this));
        m_tree->setUniformRowHeights(true);
        m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_tree->setItemDelegateForColumn(TreeModel::Share, new ShareDelegate(this));
        m_tree->setAccessibleName(tx("Ordnerbaum"));
        m_tree->header()->setStretchLastSection(false);
        m_tree->header()->setSectionResizeMode(QHeaderView::Fixed);
        m_tree->header()->setSectionResizeMode(TreeModel::Name, QHeaderView::Stretch);
        for (const auto& [c, w] : {std::pair{TreeModel::Size, 90}, {TreeModel::Share, 170}, {TreeModel::Files, 90}, {TreeModel::Date, 100}}) m_tree->header()->resizeSection(c, w);
        m_tree->sortByColumn(TreeModel::Size, Qt::DescendingOrder);
        m_tree->setSortingEnabled(true);
        m_views->addWidget(m_tree);
        m_files = new QTreeWidget;
        m_files->setHeaderLabels({tx("Datei"), tx("Größe"), tx("Geändert"), tx("Ordner")});
        m_files->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_types = new QTreeWidget;
        m_types->setHeaderLabels({tx("Endung"), tx("Größe"), tx("Dateien")});
        m_types->setSelectionMode(QAbstractItemView::NoSelection);
        for (auto* w : {m_files, m_types}) {
            w->setRootIsDecorated(false);
            w->setUniformRowHeights(true);
            w->setTextElideMode(Qt::ElideMiddle);
            w->header()->setStretchLastSection(false);
            m_views->addWidget(w);
        }
        m_files->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_files->header()->setSectionResizeMode(3, QHeaderView::Stretch);
        m_types->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_views->setMinimumHeight(300);
        m_views->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);   // fuellt den Platz, statt die Seite zu verlaengern
        auto* acts = new QHBoxLayout;
        m_show = button(tx("Im Explorer zeigen"));
        m_copy = button(tx("Pfad kopieren"));
        m_move = button(tx("Verschieben …"));
        m_delete = button(tx("In den Papierkorb …"), "primary");
        for (auto* b : {m_show, m_copy}) acts->addWidget(b);
        acts->addStretch();
        for (auto* b : {m_move, m_delete}) acts->addWidget(b);
        m_card->body->addLayout(acts);
        m_info = label("", "muted", true);
        m_card->body->addWidget(m_info);
        m_card->body->addWidget(m_views, 1);
        m_card->hide();
        content->addWidget(m_card, 1);
        content->addWidget(m_hint = label(tx("Windows, installierte Programme und Profilordner sind gegen Löschen gesperrt. Dateien mit Hardlinks zählt die Messung mehrfach, deshalb wirkt der Windows-Ordner größer, als er ist."), "muted", true));
        content->addStretch(0);

        connect(tabs, &QButtonGroup::idClicked, this, [this](int i) { m_views->setCurrentIndex(i); selectionChanged(); });
        connect(m_folder, &QPushButton::clicked, this, [this] {
            const QString d = QFileDialog::getExistingDirectory(this, tx("Ordner wählen"), QDir::homePath());
            if (!d.isEmpty()) scan(d, 0, 6);
        });
        connect(m_cancelBtn, &QPushButton::clicked, this, [this] { m_progress->cancel = true; m_cancelBtn->setEnabled(false); });
        connect(m_tree->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { selectionChanged(); });
        connect(m_files, &QTreeWidget::itemSelectionChanged, this, [this] { selectionChanged(); });
        connect(m_show, &QPushButton::clicked, this, [this] { if (const auto l = selected(); !l.isEmpty()) storage::showInExplorer(m_data->path(l[0])); });
        connect(m_copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(paths(selected()).join("\n")); });
        connect(m_move, &QPushButton::clicked, this, [this] { moveSelected(); });
        connect(m_delete, &QPushButton::clicked, this, [this] { deleteSelected(); });
        for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(m_tree), static_cast<QAbstractItemView*>(m_files)}) {
            v->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(v, &QWidget::customContextMenuRequested, this, [this, v](const QPoint& p) {
                if (selected().isEmpty()) return;
                QMenu m(this);
                for (auto* b : {m_show, m_copy, m_move, m_delete}) { auto* act = m.addAction(b->text(), b, &QPushButton::click); act->setEnabled(b->isEnabled()); }
                m.exec(v->viewport()->mapToGlobal(p));
            });
            auto* del = new QShortcut(QKeySequence::Delete, v);
            del->setContext(Qt::WidgetShortcut);
            connect(del, &QShortcut::activated, m_delete, &QPushButton::click);
        }
        connect(&m_tick, &QTimer::timeout, this, [this] { progress(); });
        m_tick.setInterval(200);
    }
    ~StoragePage() override { m_progress->cancel = true; }
    void activated() override { loadDrives(); }
private:
    void loadDrives() {
        runAsync(this, [] { return readVolumes(); }, [this](const QList<VolumeInfo>& l) {
            clearLayout(m_drives);
            m_driveButtons.clear();
            for (const auto& v : l) {
                if (v.root.size() != 3) continue;
                const QString type = !v.rotational ? tx("Laufwerk") : *v.rotational ? "HDD" : "SSD";
                auto* b = button(QString(tx("%1 %2  ·  %3 frei")).arg(type, v.root.left(2), formatBytes(double(v.free))));
                b->setEnabled(!m_busy);
                connect(b, &QPushButton::clicked, this, [this, v] { scan(v.root, v.total - v.free, v.rotational.value_or(false) ? 2 : 8); });
                m_drives->addWidget(b);
                m_driveButtons << b;
            }
        });
    }
    void setBusy(bool on) {
        m_busy = on;
        for (auto* b : std::as_const(m_driveButtons)) b->setEnabled(!on);
        m_folder->setEnabled(!on);
        selectionChanged();
    }
    void progress() {
        const quint64 b = m_progress->bytes;
        m_state->setText(QString(tx("%1 mit %2 gemessen …")).arg(fileCount(m_progress->files), formatBytes(double(b))));
        if (m_expected) m_bar->setValue(int(std::min<quint64>(b * 1000 / m_expected, 990)));
    }
    void scan(const QString& path, quint64 expected, int threads) {
        if (m_busy) return;
        m_model->setTree(nullptr);
        m_files->clear();
        m_types->clear();
        m_data.reset();
        m_card->hide();
        setBusy(true);
        m_expected = expected;
        m_progress = std::make_shared<StorageTree::Progress>();
        m_bar->setRange(0, expected ? 1000 : 0);
        m_bar->setValue(0);
        m_bar->show();
        m_cancelBtn->setEnabled(true);
        m_cancelBtn->show();
        m_tick.start();
        runAsync(this, [path, threads, p = m_progress] { return StorageTree::scan(path, *p, threads); }, [this](const std::shared_ptr<StorageTree>& t) {
            m_tick.stop();
            m_bar->hide();
            m_cancelBtn->hide();
            m_data = t;
            setBusy(false);
            if (!t) { m_state->setText(m_progress->cancel ? tx("Abgebrochen.") : tx("Dieser Ordner lässt sich nicht lesen.")); return; }
            m_state->setText(summary());
            m_card->show();
            m_model->setTree(t);
            m_model->sort(m_tree->header()->sortIndicatorSection(), m_tree->header()->sortIndicatorOrder());
            m_tree->expand(m_model->index(0, 0));
            m_tree->setCurrentIndex({});
            fillLists();
        });
    }
    QString summary() const {
        const auto& r = m_data->node(0);
        QString s = QString(tx("Gemessen in %1  ·  %2 in %3")).arg(m_data->path(0), formatBytes(double(r.size)), fileCount(r.files));
        if (m_data->denied()) s += QString(tx(". %1 Ordner sind ohne Administratorrechte nicht lesbar und fehlen in der Summe")).arg(count(m_data->denied()));
        return s + ".";
    }
    void fillLists() {
        m_files->clear();
        for (const quint32 i : m_data->largestFiles(200)) {
            const auto& n = m_data->node(i);
            auto* it = new QTreeWidgetItem(m_files, {m_data->name(i), formatBytes(double(n.size)), numberLocale().toString(QDateTime::fromSecsSinceEpoch(n.modified).date(), tx("dd.MM.yyyy")), m_data->path(n.parent)});
            it->setData(0, Qt::UserRole, i);
            it->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            it->setToolTip(0, m_data->path(i));
        }
        m_types->clear();
        QList<QPair<QString, StorageTree::Type>> types;
        for (auto i = m_data->types().cbegin(); i != m_data->types().cend(); ++i) types << qMakePair(i.key(), i.value());
        std::sort(types.begin(), types.end(), [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
        for (const auto& [ext, t] : types.first(std::min<qsizetype>(types.size(), 100))) {
            auto* it = new QTreeWidgetItem(m_types, {ext.isEmpty() ? tx("ohne Endung") : "." + ext, formatBytes(double(t.bytes)), count(t.files)});
            for (int c : {1, 2}) it->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
        }
        selectionChanged();
    }
    /// Ausgewaehlte Eintraege ohne solche, die schon in einem ausgewaehlten Ordner liegen.
    QList<quint32> selected() const {
        QList<quint32> l;
        if (!m_data) return l;
        if (m_views->currentIndex() == 0) { for (const auto& i : m_tree->selectionModel()->selectedRows()) l << TreeModel::id(i); }
        else if (m_views->currentIndex() == 1) for (const auto* i : m_files->selectedItems()) l << i->data(0, Qt::UserRole).toUInt();
        l.removeIf([this](quint32 i) { return m_data->node(i).flags & (StorageTree::Small | StorageTree::Removed); });
        const QSet<quint32> all(l.cbegin(), l.cend());
        l.removeIf([&](quint32 i) { while (i) if (all.contains(i = m_data->node(i).parent)) return true; return false; });
        return l;
    }
    QStringList paths(const QList<quint32>& l) const { QStringList p; for (auto i : l) p << m_data->path(i); return p; }
    quint64 bytes(const QList<quint32>& l) const { quint64 b = 0; for (auto i : l) b += m_data->node(i).size; return b; }
    void selectionChanged() {
        const auto l = selected();
        const int serial = ++m_serial;
        m_show->setEnabled(l.size() == 1);
        m_copy->setEnabled(!l.isEmpty());
        m_move->setEnabled(false);
        m_delete->setEnabled(false);
        const QString text = l.isEmpty() ? QString(tx("Wähle Ordner oder Dateien aus, mehrere mit Strg oder Umschalt."))
            : QString(tx("%1 ausgewählt, %2")).arg(l.size() == 1 ? tx("1 Eintrag") : count(quint64(l.size())) + tx(" Einträge"), formatBytes(double(bytes(l))));
        m_info->setText(text);
        if (l.isEmpty() || m_busy) return;
        // Die Pruefung greift auf den Datentraeger zu und laeuft deshalb im Hintergrund.
        runAsync(this, [p = paths(l)] {
            for (const auto& x : p) if (const QString why = storage::blockReason(x); !why.isEmpty()) return QFileInfo(x).fileName() + ": " + why;
            return QString();
        }, [this, serial, text](const QString& why) {
            if (serial != m_serial || m_busy) return;
            m_move->setEnabled(why.isEmpty());
            m_delete->setEnabled(why.isEmpty());
            if (!why.isEmpty()) m_info->setText(text + ". " + why);
        });
    }
    QString listing(const QStringList& p) const {
        QString s = p.first(std::min<qsizetype>(p.size(), 8)).join("\n");
        return p.size() > 8 ? s + QString(tx("\n… und %1 weitere")).arg(p.size() - 8) : s;
    }
    static QString appWarning(const QStringList& p) {
        for (const auto& x : p) if (x.contains("\\AppData\\", Qt::CaseInsensitive)) return tx("\n\nAchtung: In AppData speichern Programme Einstellungen, Anmeldungen und Spielstände.");
        return {};
    }
    void deleteSelected() {
        const auto l = selected();
        const auto p = paths(l);
        if (l.isEmpty() || !confirm(this, tx("In den Papierkorb legen"), QString(tx("%1 in den Papierkorb legen?\n\n%2%3\n\nSpiele und Programme entfernst du besser über ihren Launcher oder die Windows-Einstellungen. Der Platz wird erst frei, wenn du den Papierkorb leerst. Bis dahin kannst du alles wiederherstellen."))
                .arg(formatBytes(double(bytes(l))), listing(p), appWarning(p)), tx("In den Papierkorb"))) return;
        run(l, p, {});
    }
    void moveSelected() {
        const auto l = selected();
        const auto p = paths(l);
        if (l.isEmpty()) return;
        const QString to = QFileDialog::getExistingDirectory(this, tx("Zielordner wählen"), {});
        if (to.isEmpty()) return;
        if (const QString why = storage::targetReason(to); !why.isEmpty()) { notify(this, tx("Verschieben nicht möglich"), why); return; }
        if (!confirm(this, tx("Verschieben"), QString(tx("%1 verschieben nach %2?\n\n%3%4\n\nProgramme und Spiele finden verschobene Dateien meist nicht mehr. Nutze für sie die Verschieben-Funktion des Launchers."))
                .arg(formatBytes(double(bytes(l))), QDir::toNativeSeparators(to), listing(p), appWarning(p)), tx("Verschieben"))) return;
        run(l, p, to);
    }
    void run(const QList<quint32>& l, const QStringList& p, const QString& target) {
        setBusy(true);
        m_state->setText(target.isEmpty() ? tx("Einträge werden in den Papierkorb gelegt …") : tx("Einträge werden verschoben …"));
        runAsync(this, [p, target, w = reinterpret_cast<void*>(window()->winId())] { return target.isEmpty() ? storage::recycle(p, w) : storage::move(p, target, w); },
                 [this, l, p, target](const storage::Outcome& o) {
            quint64 freed = 0;
            for (int i = 0; i < l.size(); ++i) if (o.done.contains(p[i])) { freed += m_data->node(l[i]).size; m_model->remove(l[i]); }
            setBusy(false);
            fillLists();
            m_state->setText(QString(target.isEmpty() ? tx("%1 liegen im Papierkorb. Leeren kannst du ihn im Reiniger. ") : tx("%1 verschoben. ")).arg(formatBytes(double(freed))) + summary());
            loadDrives();
            if (!o.result) report(o.result);
        });
    }
    QHBoxLayout* m_drives;
    QList<QPushButton*> m_driveButtons;
    QPushButton *m_folder, *m_cancelBtn, *m_show, *m_copy, *m_move, *m_delete;
    QLabel *m_state, *m_info, *m_hint;
    QProgressBar* m_bar;
    Card* m_card;
    QStackedWidget* m_views;
    QTreeView* m_tree;
    QTreeWidget *m_files, *m_types;
    TreeModel* m_model;
    std::shared_ptr<StorageTree> m_data;
    std::shared_ptr<StorageTree::Progress> m_progress = std::make_shared<StorageTree::Progress>();
    QTimer m_tick;
    quint64 m_expected = 0;
    int m_serial = 0;
    bool m_busy = false;
};
} // namespace
Page* createStoragePage(Application& a) { return new StoragePage(a); }
} // namespace titan::ui
