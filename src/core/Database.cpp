#include "titan/core/Database.h"
#include "titan/core/Logger.h"
#include <QMutexLocker>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>

namespace titan {
Database::Database(QString file) : m_file(std::move(file)) {}

bool Database::with(const std::function<bool(QSqlDatabase&)>& fn) {
    QMutexLocker lock(&m_mutex);
    const QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", name);
        db.setDatabaseName(m_file);
        db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=4000");
        if (db.open()) {
            ok = fn(db);
            db.close();
        } else {
            Log::error("db", "Datenbank nicht verfuegbar: " + db.lastError().text());
        }
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

bool Database::open(QString* error) {
    static const char* schema[] = {
        "PRAGMA journal_mode=WAL",
        "CREATE TABLE IF NOT EXISTS changes(id INTEGER PRIMARY KEY AUTOINCREMENT, session TEXT NOT NULL,"
        " module TEXT NOT NULL, kind TEXT NOT NULL, target TEXT NOT NULL, description TEXT NOT NULL,"
        " old_value TEXT NOT NULL, new_value TEXT NOT NULL, created INTEGER NOT NULL, state INTEGER NOT NULL,"
        " temporary INTEGER NOT NULL, note TEXT NOT NULL DEFAULT '')",
        "CREATE TABLE IF NOT EXISTS games(id TEXT PRIMARY KEY, name TEXT NOT NULL, exe TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS game_sessions(id INTEGER PRIMARY KEY AUTOINCREMENT, game TEXT NOT NULL,"
        " started INTEGER NOT NULL, ended INTEGER NOT NULL, boosted INTEGER NOT NULL, stats TEXT NOT NULL, series TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS benchmarks(id INTEGER PRIMARY KEY AUTOINCREMENT, label TEXT NOT NULL,"
        " created INTEGER NOT NULL, data TEXT NOT NULL)",
    };
    return with([&](QSqlDatabase& db) {
        for (const char* sql : schema) {
            QSqlQuery q(db);
            if (!q.exec(sql)) {
                Log::error("db", q.lastError().text());
                if (error) *error = q.lastError().text();
                return false;
            }
        }
        return true;
    });
}

bool Database::exec(const QString& sql, const QVariantList& args, qint64* insertId) {
    return with([&](QSqlDatabase& db) {
        QSqlQuery q(db);
        q.prepare(sql);
        for (const auto& a : args) q.addBindValue(a);
        if (!q.exec()) { Log::error("db", q.lastError().text() + " | " + sql); return false; }
        if (insertId) *insertId = q.lastInsertId().toLongLong();
        return true;
    });
}

QList<QVariantMap> Database::query(const QString& sql, const QVariantList& args, bool* ok) {
    QList<QVariantMap> rows;
    const bool success = with([&](QSqlDatabase& db) {
        QSqlQuery q(db);
        q.setForwardOnly(true);
        q.prepare(sql);
        for (const auto& a : args) q.addBindValue(a);
        if (!q.exec()) { Log::error("db", q.lastError().text() + " | " + sql); return false; }
        while (q.next()) {
            const QSqlRecord r = q.record();
            QVariantMap m;
            for (int i = 0; i < r.count(); ++i) m.insert(r.fieldName(i), r.value(i));
            rows.append(m);
        }
        return true;
    });
    if (ok) *ok = success;
    return rows;
}
} // namespace titan
