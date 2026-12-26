#include "titan/core/Language.h"
#include "titan/core/BackupManager.h"
#include "titan/core/Logger.h"
#include <QJsonDocument>
#include <QMutexLocker>
#include <QUuid>

namespace titan {
namespace {
QString toJson(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject fromJson(const QVariant& v) { return QJsonDocument::fromJson(v.toString().toUtf8()).object(); }
}

BackupManager::BackupManager(Database& db, QObject* parent) : QObject(parent), m_db(db) {}

void BackupManager::addHandler(std::unique_ptr<IChangeHandler> h) {
    const QString k = h->kind();
    m_handlers[k] = std::move(h);
}

IChangeHandler* BackupManager::handler(const QString& kind) const {
    const auto it = m_handlers.find(kind);
    return it == m_handlers.end() ? nullptr : it->second.get();
}

QString BackupManager::newSession() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

ValueResult<qint64> BackupManager::apply(const ChangeRequest& rq) {
    qint64 id = 0;
    {
        QMutexLocker lock(&m_mutex);
        IChangeHandler* h = handler(rq.kind);
        if (!h) return Result::fail(tx("Unbekannte Änderungsart: ") + rq.kind, Result::Code::NotAllowed);

        const auto before = h->read(rq.target);
        if (!before)
            return Result::fail(tx("Der aktuelle Wert ist nicht lesbar, deshalb wurde nichts geändert. ") + before.result.message,
                                before.result.code);
        if (before.value == rq.newValue) return qint64(0);

        // Erst sichern, dann schreiben: ein Absturz dazwischen bleibt so wiederherstellbar.
        if (!m_db.exec("INSERT INTO changes(session,module,kind,target,description,old_value,new_value,created,state,temporary)"
                       " VALUES(?,?,?,?,?,?,?,?,?,?)",
                       {rq.session, rq.module, rq.kind, rq.target, rq.description, toJson(before.value), toJson(rq.newValue),
                        QDateTime::currentMSecsSinceEpoch(), int(ChangeRecord::Pending), rq.temporary ? 1 : 0}, &id))
            return Result::fail(tx("Die Sicherung konnte nicht gespeichert werden, deshalb wurde nichts geändert."));

        const Result wr = h->write(rq.target, rq.newValue);
        const auto after = h->read(rq.target);
        if (!wr || !after || after.value != rq.newValue) {
            if (after && after.value != before.value) {
                const Result rb = h->write(rq.target, before.value);
                if (!rb) {
                    // Eintrag bleibt aktiv, damit der Benutzer ihn erneut zuruecksetzen kann.
                    setState(id, ChangeRecord::Applied, tx("Rücksetzen nach Fehler nicht gelungen: ") + rb.message);
                    return Result::fail(tx("Änderung unvollständig, siehe Wiederherstellung: ") + rb.message);
                }
            }
            const QString why = wr ? QString(tx("Windows hat den neuen Wert nicht übernommen.")) : wr.message;
            setState(id, ChangeRecord::Failed, why);
            Log::warn("backup", rq.description + " fehlgeschlagen: " + why);
            return Result::fail(why, wr ? Result::Code::Failed : wr.code);
        }
        setState(id, ChangeRecord::Applied);
        Log::info("backup", QString("#%1 %2: %3").arg(id).arg(rq.module, rq.description));
    }
    emit changed();
    return id;
}

Result BackupManager::revertRecord(const ChangeRecord& r, bool force) {
    IChangeHandler* h = handler(r.kind);
    if (!h) return Result::fail(tx("Keine Wiederherstellung für ") + r.kind + tx(" verfügbar."));
    const auto now = h->read(r.target);
    if (!now) {
        if (now.result.code == Result::Code::Gone) {
            setState(r.id, ChangeRecord::Obsolete, now.result.message);
            return Result::success();
        }
        return now.result;
    }
    if (now.value != r.oldValue) {
        if (now.value != r.newValue && !force)
            return Result::fail(tx("Der Wert wurde seitdem von anderer Seite geändert."), Result::Code::Conflict);
        if (const Result w = h->write(r.target, r.oldValue); !w) return w;
        const auto check = h->read(r.target);
        if (!check || check.value != r.oldValue)
            return Result::fail(tx("Windows hat den ursprünglichen Wert nicht übernommen."));
    }
    setState(r.id, ChangeRecord::Reverted);
    Log::info("backup", QString("#%1 zurückgesetzt: %2").arg(r.id).arg(r.description));
    return Result::success();
}

Result BackupManager::revert(qint64 id, bool force) {
    Result res;
    {
        QMutexLocker lock(&m_mutex);
        const auto list = load("id=? AND state IN (0,1)", {id});
        if (list.isEmpty()) return Result::fail(tx("Diese Änderung ist nicht mehr aktiv."), Result::Code::NotFound);
        res = revertRecord(list.first(), force);
    }
    emit changed();
    return res;
}

BackupManager::Summary BackupManager::revertSession(const QString& session) {
    Summary s;
    {
        QMutexLocker lock(&m_mutex);
        // Neueste zuerst, damit mehrfach geaenderte Werte beim Original landen.
        for (const auto& r : load("session=? AND state IN (0,1)", {session})) {
            const Result res = revertRecord(r, false);
            if (res) { ++s.reverted; continue; }
            if (r.temporary && res.code == Result::Code::Conflict) {
                setState(r.id, ChangeRecord::Obsolete, res.message);   // Benutzerwahl hat Vorrang
                continue;
            }
            s.problems << r.description + ": " + res.message;
        }
    }
    emit changed();
    return s;
}

BackupManager::Summary BackupManager::recover() {
    Summary s;
    {
        QMutexLocker lock(&m_mutex);
        for (const auto& r : load("state=0 OR (state=1 AND temporary=1)", {})) {
            if (r.temporary) {
                const Result res = revertRecord(r, false);
                if (res) ++s.reverted;
                else if (res.code == Result::Code::Conflict) setState(r.id, ChangeRecord::Obsolete, res.message);
                else s.problems << r.description + ": " + res.message;
                continue;
            }
            IChangeHandler* h = handler(r.kind);
            const auto now = h ? h->read(r.target) : ValueResult<QJsonObject>(Result::fail(tx("Kein Handler")));
            if (!now) continue;
            if (now.value == r.oldValue) setState(r.id, ChangeRecord::Failed, tx("Durch Programmende unterbrochen, nichts geändert."));
            else setState(r.id, ChangeRecord::Applied, tx("Nach Unterbrechung geprüft."));
        }
    }
    emit changed();
    return s;
}

QList<ChangeRecord> BackupManager::history(int limit) { return load("1=1", {}).mid(0, limit); }
QList<ChangeRecord> BackupManager::active() { return load("state IN (0,1)", {}); }

void BackupManager::setState(qint64 id, ChangeRecord::State st, const QString& note) {
    m_db.exec("UPDATE changes SET state=?, note=? WHERE id=?", {int(st), note.isNull() ? QString("") : note, id});
}

QList<ChangeRecord> BackupManager::load(const QString& where, const QVariantList& args) {
    QList<ChangeRecord> out;
    for (const auto& m : m_db.query("SELECT * FROM changes WHERE " + where + " ORDER BY id DESC", args)) {
        ChangeRecord r;
        r.id = m["id"].toLongLong();
        r.session = m["session"].toString();
        r.module = m["module"].toString();
        r.kind = m["kind"].toString();
        r.target = m["target"].toString();
        r.description = m["description"].toString();
        r.note = m["note"].toString();
        r.oldValue = fromJson(m["old_value"]);
        r.newValue = fromJson(m["new_value"]);
        r.created = QDateTime::fromMSecsSinceEpoch(m["created"].toLongLong());
        r.state = ChangeRecord::State(m["state"].toInt());
        r.temporary = m["temporary"].toBool();
        out.append(r);
    }
    return out;
}
} // namespace titan
