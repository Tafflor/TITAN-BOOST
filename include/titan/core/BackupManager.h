#pragma once
#include "titan/core/Database.h"
#include "titan/core/Result.h"
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <map>
#include <memory>

namespace titan {

/// Liest und schreibt genau eine Art von Systemeinstellung.
class IChangeHandler {
public:
    virtual ~IChangeHandler() = default;
    virtual QString kind() const = 0;
    /// Code::Gone bedeutet: Das Ziel gibt es nicht mehr, es ist nichts wiederherzustellen.
    virtual ValueResult<QJsonObject> read(const QString& target) = 0;
    virtual Result write(const QString& target, const QJsonObject& value) = 0;
};

struct ChangeRecord {
    enum State { Pending = 0, Applied = 1, Reverted = 2, Failed = 3, Obsolete = 4 };
    qint64 id = 0;
    QString session, module, kind, target, description, note;
    QJsonObject oldValue, newValue;
    QDateTime created;
    State state = Pending;
    bool temporary = false;
};

struct ChangeRequest {
    QString session, module, kind, target, description;
    QJsonObject newValue;
    /// Temporaere Aenderungen werden nach einem Absturz oder Neustart automatisch zurueckgesetzt.
    bool temporary = false;
};

/// Einziger Weg, auf dem TITAN BOOST Systemeinstellungen aendert.
/// Ablauf: alten Wert lesen, dauerhaft sichern, schreiben, gegenlesen. Schlaegt ein Schritt fehl,
/// wird nicht geaendert oder sofort zurueckgesetzt.
class BackupManager : public QObject {
    Q_OBJECT
public:
    explicit BackupManager(Database& db, QObject* parent = nullptr);
    void addHandler(std::unique_ptr<IChangeHandler> handler);

    static QString newSession();
    /// value = Id des Eintrags; 0, wenn der Zielwert schon gesetzt war.
    ValueResult<qint64> apply(const ChangeRequest& request);
    /// Meldet Code::Conflict, wenn der Wert seitdem von anderer Seite geaendert wurde.
    Result revert(qint64 id, bool force = false);
    struct Summary { int reverted = 0; QStringList problems; };
    Summary revertSession(const QString& session);
    /// Nach dem Programmstart: temporaere und unterbrochene Aenderungen aufraeumen.
    Summary recover();
    QList<ChangeRecord> history(int limit = 500);
    QList<ChangeRecord> active();

signals:
    void changed();

private:
    Result revertRecord(const ChangeRecord& r, bool force);
    void setState(qint64 id, ChangeRecord::State s, const QString& note = {});
    QList<ChangeRecord> load(const QString& where, const QVariantList& args);
    IChangeHandler* handler(const QString& kind) const;
    Database& m_db;
    QRecursiveMutex m_mutex;
    std::map<QString, std::unique_ptr<IChangeHandler>> m_handlers;
};

} // namespace titan
