#pragma once
#include <QSqlDatabase>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <QRecursiveMutex>

namespace titan {

/// Threadsicherer SQLite-Zugriff. Jeder Aufruf nutzt eine kurzlebige eigene Verbindung,
/// weil Qt-Verbindungen an ihren Thread gebunden sind.
class Database {
public:
    explicit Database(QString file);
    bool open(QString* error = nullptr);
    /// Liefert false bei einem Fehler, der Fehler wird protokolliert.
    bool exec(const QString& sql, const QVariantList& args = {}, qint64* insertId = nullptr);
    QList<QVariantMap> query(const QString& sql, const QVariantList& args = {}, bool* ok = nullptr);

private:
    bool with(const std::function<bool(QSqlDatabase&)>& fn);
    QString m_file;
    QRecursiveMutex m_mutex;
};

} // namespace titan
