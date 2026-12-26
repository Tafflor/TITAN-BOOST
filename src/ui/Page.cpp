#include "titan/core/Language.h"
#include "titan/ui/Page.h"
#include "titan/core/Async.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"

namespace titan::ui {
namespace {
/// Umbrechende Texte melden als Mindesthoehe die fuer eine sehr schmale Spalte. Die Seite waere damit viel zu lang.
/// QScrollArea fragt danach selbst heightForWidth fuer die echte Breite ab.
class PageBody : public QWidget {
public:
    QSize minimumSizeHint() const override {
        const QSize s = QWidget::minimumSizeHint();
        return layout() && layout()->hasHeightForWidth() ? QSize(s.width(), 0) : s;
    }
};
}
Page::Page(Application& a, const QString& title, const QString& sub, QWidget* parent) : QScrollArea(parent), app(a) {
    setWidgetResizable(true);
    setFrameShape(NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* w = new PageBody;
    w->setObjectName("page");
    content = new QVBoxLayout(w);
    content->setContentsMargins(28, 24, 28, 28);
    content->setSpacing(16);
    auto* v = new QVBoxLayout;
    v->setSpacing(2);
    v->addWidget(label(title, "title"));
    v->addWidget(label(sub, "muted", true));
    titleRow = new QHBoxLayout;
    titleRow->setSpacing(10);
    titleRow->addLayout(v, 1);
    content->addLayout(titleRow);
    setWidget(w);
}

bool Page::report(const Result& r) {
    if (r) return true;
    if (r.code == Result::Code::AccessDenied && !win::isElevated()) {
        if (confirm(this, tx("Administratorrechte nötig"), tx("Diese Änderung betrifft alle Benutzer des PCs. Windows erlaubt sie nur mit Administratorrechten.\n\nTITAN BOOST jetzt als Administrator neu starten?"), tx("Neu starten"))
            && win::relaunchElevated())
            QCoreApplication::quit();
        return false;
    }
    notify(this, tx("Nicht geändert"), r.message);
    return false;
}

ProcessTable::ProcessTable(Sort s, QWidget* parent) : QWidget(parent), m_sort(s) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto* top = new QHBoxLayout;
    m_hideSystem = new QCheckBox(tx("Nur eigene Programme zeigen"));
    m_hideSystem->setChecked(true);
    m_close = button(tx("Programm schließen …"));
    m_close->setEnabled(false);
    top->addWidget(m_hideSystem);
    top->addStretch();
    top->addWidget(m_close);
    v->addLayout(top);
    m_table = new Table({tx("Programm"), tx("Hersteller"), "CPU", "RAM", tx("Schutz")}, 0);
    v->addWidget(m_table);
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &ProcessTable::refresh);
    connect(m_hideSystem, &QCheckBox::toggled, this, &ProcessTable::refresh);
    connect(m_close, &QPushButton::clicked, this, &ProcessTable::closeSelected);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int r = m_table->currentRow();
        m_close->setEnabled(!m_table->selectedItems().isEmpty() && r >= 0 && r < m_shown.size() && !m_shown[r].isProtected && m_shown[r].hasWindow);
    });
}
void ProcessTable::start() { m_samples = 0; refresh(); QTimer::singleShot(700, this, &ProcessTable::refresh); m_timer.start(); }

void ProcessTable::refresh() {
    if (m_busy) return;
    m_busy = true;
    runAsync(this, [s = m_sampler] { return s->sample(); }, [this](QList<win::ProcessInfo> all) {
        m_busy = false;
        ++m_samples;
        emit updated(all);
        const quint32 selected = m_table->selectedItems().isEmpty() || m_table->currentRow() >= m_shown.size() ? 0 : m_shown[m_table->currentRow()].pid;
        if (m_hideSystem->isChecked()) all.removeIf([](const auto& p) { return p.isProtected; });
        const auto n = std::min<qsizetype>(all.size(), 14);
        std::partial_sort(all.begin(), all.begin() + n, all.end(), [this](const auto& a, const auto& b) {
            return m_sort == ByCpu ? (a.cpuPercent != b.cpuPercent ? a.cpuPercent > b.cpuPercent : a.workingSet > b.workingSet) : a.workingSet > b.workingSet;
        });
        m_shown = all.mid(0, n);
        const QSignalBlocker block(m_table);
        m_table->setRowCount(int(n));
        int row = -1;
        for (int i = 0; i < n; ++i) {
            const auto& p = m_shown[i];
            m_table->set(i, 0, p.description.isEmpty() ? p.name : p.description + "  (" + p.name + ")")->setToolTip(QString("%1\nPID %2").arg(p.path).arg(p.pid));
            m_table->set(i, 1, p.company.isEmpty() ? "–" : p.company);
            m_table->set(i, 2, m_samples > 1 ? numberLocale().toString(p.cpuPercent, 'f', 1) + " %" : "…", {}, true);
            m_table->set(i, 3, formatBytes(double(p.workingSet)), {}, true);
            m_table->set(i, 4, p.isProtected ? tx(p.protectReason) : "–");
            if (p.pid == selected) row = i;
        }
        m_table->clearSelection();
        if (row >= 0) m_table->selectRow(row);
        m_close->setEnabled(row >= 0 && !m_shown[row].isProtected && m_shown[row].hasWindow);
        m_table->updateGeometry();
    });
}

void ProcessTable::closeSelected() {
    const int r = m_table->currentRow();
    if (r < 0 || r >= m_shown.size()) return;
    const auto p = m_shown[r];
    const QString name = p.description.isEmpty() ? p.name : p.description;
    if (!confirm(this, tx("Programm schließen"), QString(tx("„%1“ schließen?\n\nDas Programm wird normal geschlossen und kann nach ungespeicherten Änderungen fragen. Du musst es bei Bedarf selbst neu starten.")).arg(name), tx("Schließen"))) return;
    if (const auto res = win::requestClose(p.pid, p.created); !res) notify(this, tx("Nicht geschlossen"), res.message);
    refresh();
}
} // namespace titan::ui
