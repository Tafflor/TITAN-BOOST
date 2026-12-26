#pragma once
#include "titan/core/Result.h"
#include <QHash>
#include <QString>
#include <QStringList>
#include <atomic>
#include <memory>
#include <vector>

namespace titan {

/// Ordnerbaum mit Groessen. Kompakt abgelegt, damit ganze Laufwerke in den Speicher passen.
/// Dateien unter kSmall werden je Ordner zu einem Eintrag zusammengefasst.
class StorageTree {
public:
    static constexpr quint64 kSmall = 100 * 1024;
    enum Flag : quint8 { Directory = 1, Small = 2, Denied = 4, Removed = 8 };
    enum Sort { ByName, BySize, ByFiles, ByDate };
    struct Node {
        quint64 size = 0, nameAt = 0;
        quint32 parent = 0, first = 0, count = 0, files = 0, modified = 0;   ///< modified: Unixzeit
        quint16 nameLen = 0;
        quint8 flags = 0;
    };
    struct Type { quint64 bytes = 0, files = 0; };
    struct Progress { std::atomic<quint64> files{0}, bytes{0}; std::atomic_bool cancel{false}; };

    /// Liest nur. Folgt keinen Verknuepfungen. nullptr bei Abbruch oder ungueltigem Ordner.
    static std::shared_ptr<StorageTree> scan(const QString& path, Progress& progress, int threads = 4);

    const Node& node(quint32 i) const { return m_nodes[i]; }
    quint32 size() const { return quint32(m_nodes.size()); }
    quint32 child(quint32 parent, quint32 row) const { return m_order[m_nodes[parent].first + row]; }
    quint32 row(quint32 i) const { return m_row[i]; }
    QString name(quint32 i) const;
    QString path(quint32 i) const;
    void sort(Sort by, bool descending);
    /// Nimmt einen geloeschten oder verschobenen Eintrag aus dem Baum und korrigiert die Summen.
    void remove(quint32 i);
    std::vector<quint32> largestFiles(size_t n) const;
    const QHash<QString, Type>& types() const { return m_types; }
    quint32 denied() const { return m_denied; }
private:
    void sortRange(quint32 parent);
    std::vector<Node> m_nodes;
    std::vector<char16_t> m_names;
    std::vector<quint32> m_order, m_row;
    QHash<QString, Type> m_types;
    quint32 m_denied = 0;
    Sort m_by = BySize;
    bool m_desc = true;
};

namespace storage {
/// Leer, wenn der Benutzer den Eintrag loeschen oder verschieben darf, sonst der Grund.
QString blockReason(const QString& path);
/// Leer, wenn dorthin verschoben werden darf.
QString targetReason(const QString& directory);
/// Ueber die Windows-Shell, also mit deren Fortschritt, Rueckfragen und Papierkorb.
/// done enthaelt die Pfade, die danach wirklich nicht mehr am alten Ort liegen.
struct Outcome { Result result = Result::success(); QStringList done; };
Outcome recycle(const QStringList& paths, void* ownerWindow, bool silent = false);
Outcome move(const QStringList& paths, const QString& directory, void* ownerWindow, bool silent = false);
void showInExplorer(const QString& path);
} // namespace storage
} // namespace titan
