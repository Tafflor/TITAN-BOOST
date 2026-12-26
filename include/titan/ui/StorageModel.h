#pragma once
#include "titan/core/Language.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/StorageTree.h"
#include "titan/ui/Theme.h"
#include <QAbstractItemModel>
#include <QApplication>
#include <QDateTime>
#include <QLocale>
#include <QPainter>
#include <QPixmap>

namespace titan::ui {
inline QString count(quint64 n) { return numberLocale().toString(n); }
inline QString fileCount(quint64 n) { return count(n) + (n == 1 ? tx(" Datei") : tx(" Dateien")); }
inline QPixmap glyphPixmap(char16_t g, const QColor& c) {
    const qreal dpr = qApp->devicePixelRatio();
    QPixmap p(QSize(18, 18) * dpr);
    p.setDevicePixelRatio(dpr);
    p.fill(Qt::transparent);
    QPainter q(&p);
    q.setFont(iconFont(15));
    q.setPen(c);
    q.drawText(QRect(0, 0, 18, 18), Qt::AlignCenter, QString(QChar(g)));
    return p;
}

inline QPixmap folderPixmap() {
    const qreal dpr = qApp->devicePixelRatio();
    QPixmap p(QSize(18, 18) * dpr);
    p.setDevicePixelRatio(dpr);
    p.fill(Qt::transparent);
    QPainter q(&p);
    q.setRenderHint(QPainter::Antialiasing);
    q.setPen(Qt::NoPen);
    q.setBrush(color::fps.darker(125));
    q.drawRoundedRect(QRectF(1, 3, 8, 6), 1.5, 1.5);
    q.setBrush(color::fps);
    q.drawRoundedRect(QRectF(1, 5, 16, 10.5), 1.5, 1.5);
    return p;
}

/// Ordnerbaum fuer QTreeView.
class TreeModel : public QAbstractItemModel {
public:
    enum Column { Name, Size, Share, Files, Date, Columns };
    enum { ShareRole = Qt::UserRole };
    using QAbstractItemModel::QAbstractItemModel;
    void setTree(std::shared_ptr<StorageTree> t) { beginResetModel(); m_t = std::move(t); endResetModel(); }
    static quint32 id(const QModelIndex& i) { return quint32(i.internalId()); }
    // Der gescannte Ordner selbst ist die einzige oberste Zeile.
    QModelIndex index(int r, int c, const QModelIndex& p = {}) const override {
        if (!hasIndex(r, c, p)) return {};
        return createIndex(r, c, quintptr(p.isValid() ? m_t->child(id(p), quint32(r)) : 0));
    }
    QModelIndex parent(const QModelIndex& i) const override {
        if (!i.isValid() || !id(i)) return {};
        return of(m_t->node(id(i)).parent);
    }
    int rowCount(const QModelIndex& p = {}) const override {
        if (!m_t || p.column() > 0) return 0;
        return p.isValid() ? int(m_t->node(id(p)).count) : 1;
    }
    int columnCount(const QModelIndex& = {}) const override { return Columns; }
    QVariant headerData(int s, Qt::Orientation o, int role) const override {
        const QString h[] = {"Name", tx("Größe"), tx("Anteil"), tx("Dateien"), tx("Geändert")};
        if (o == Qt::Horizontal && role == Qt::DisplayRole) return h[s];
        if (o == Qt::Horizontal && role == Qt::TextAlignmentRole) return int((s == Size || s == Files ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        return {};
    }
    QVariant data(const QModelIndex& i, int role) const override {
        if (!i.isValid()) return {};
        const auto& n = m_t->node(id(i));
        if (role == Qt::DisplayRole) switch (i.column()) {
            case Name:
                if (n.flags & StorageTree::Small) return QString(tx("%1 unter 100 KB")).arg(fileCount(n.files));
                return m_t->name(id(i)) + (n.flags & StorageTree::Denied ? tx("  (kein Zugriff)") : "");
            case Size: return formatBytes(double(n.size));
            case Files: return count(n.files);
            case Date: return n.modified ? numberLocale().toString(QDateTime::fromSecsSinceEpoch(n.modified).date(), tx("dd.MM.yyyy")) : QString();
        }
        if (role == ShareRole) { const auto whole = m_t->node(id(i) ? n.parent : 0).size; return whole ? double(n.size) / double(whole) : 0.0; }
        if (role == Qt::DecorationRole && i.column() == Name) {
            return n.flags & StorageTree::Denied ? m_lock : n.flags & StorageTree::Directory ? m_folder : n.flags & StorageTree::Small ? m_more : m_file;
        }
        if (role == Qt::TextAlignmentRole) return int((i.column() == Size || i.column() == Files ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        if (role == Qt::ForegroundRole && (n.flags & (StorageTree::Small | StorageTree::Denied))) return color::muted;
        if (role == Qt::ToolTipRole && i.column() == Name) return n.flags & StorageTree::Small ? QVariant() : m_t->path(id(i));
        return {};
    }
    void sort(int c, Qt::SortOrder o) override {
        if (!m_t) return;
        emit layoutAboutToBeChanged();
        const auto old = persistentIndexList();
        m_t->sort(c == Name ? StorageTree::ByName : c == Files ? StorageTree::ByFiles : c == Date ? StorageTree::ByDate : StorageTree::BySize, o == Qt::DescendingOrder);
        QModelIndexList now;
        for (const auto& i : old) now << of(id(i), i.column());
        changePersistentIndexList(old, now);
        emit layoutChanged();
    }
    void remove(quint32 node) {
        const auto& n = m_t->node(node);
        if (!node || (n.flags & StorageTree::Removed)) return;
        const auto p = of(n.parent);
        beginRemoveRows(p, int(m_t->row(node)), int(m_t->row(node)));
        m_t->remove(node);
        endRemoveRows();
        for (auto i = p; i.isValid(); i = i.parent()) emit dataChanged(i, i.siblingAtColumn(Columns - 1));
    }
private:
    QModelIndex of(quint32 node, int c = 0) const { return createIndex(node ? int(m_t->row(node)) : 0, c, quintptr(node)); }
    std::shared_ptr<StorageTree> m_t;
    const QPixmap m_folder = folderPixmap(), m_file = glyphPixmap(0xE7C3, color::muted), m_more = glyphPixmap(0xE712, color::muted), m_lock = glyphPixmap(0xE72E, color::muted);
};
} // namespace titan::ui
