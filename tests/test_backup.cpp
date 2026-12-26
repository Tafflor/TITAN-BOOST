#include "titan/benchmark/BenchmarkEngine.h"
#include "titan/benchmark/PerformanceAnalyzer.h"
#include "titan/core/BackupManager.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

/// Einstellungen im Speicher, mit einschaltbaren Fehlern.
struct Store { QMap<QString, QJsonObject> v; bool failWrite = false, ignoreWrite = false, partial = false, failRead = false; int writes = 0; };
class FakeHandler : public IChangeHandler {
public:
    explicit FakeHandler(Store& s) : s(s) {}
    QString kind() const override { return "fake"; }
    ValueResult<QJsonObject> read(const QString& t) override {
        if (s.failRead) return Result::fail("lesefehler");
        if (!s.v.contains(t)) return Result::fail("weg", Result::Code::Gone);
        return s.v[t];
    }
    Result write(const QString& t, const QJsonObject& o) override {
        ++s.writes;
        if (s.failWrite) return Result::fail("schreibfehler", Result::Code::AccessDenied);
        if (s.partial) { s.partial = false; s.v[t] = {{"x", 999}}; return Result::success(); }
        if (!s.ignoreWrite) s.v[t] = o;
        return Result::success();
    }
    Store& s;
};
static QJsonObject val(int x) { return {{"x", x}}; }

class TestBackup : public QObject {
    Q_OBJECT
    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<Database> db;
    std::unique_ptr<BackupManager> b;
    Store store;
    void open() {
        db = std::make_unique<Database>(dir->path() + "/t.db");
        QVERIFY(db->open());
        b = std::make_unique<BackupManager>(*db);
        b->addHandler(std::make_unique<FakeHandler>(store));
        registerSystemHandlers(*b);
    }
    ValueResult<qint64> set(int x, const QString& session = "s", bool temp = false, const QString& target = "a") {
        return b->apply({session, "Test", "fake", target, "Test", val(x), temp});
    }
private slots:
    void init() { store = {}; store.v["a"] = val(1); store.v["b"] = val(5); b.reset(); db.reset(); dir = std::make_unique<QTemporaryDir>(); open(); }

    void applyAndRevert() {
        QSignalSpy spy(b.get(), &BackupManager::changed);
        const auto r = set(2);
        QVERIFY(r && r.value > 0);
        QCOMPARE(store.v["a"], val(2));
        const auto h = b->active();
        QCOMPARE(h.size(), 1);
        QCOMPARE(h[0].oldValue, val(1));
        QCOMPARE(h[0].newValue, val(2));
        QCOMPARE(h[0].module, QString("Test"));
        QVERIFY(h[0].created.secsTo(QDateTime::currentDateTime()) < 5);
        QVERIFY(b->revert(r.value));
        QCOMPARE(store.v["a"], val(1));
        QVERIFY(b->active().isEmpty());
        QCOMPARE(b->revert(r.value).code, Result::Code::NotFound);
        QVERIFY(spy.count() >= 2);
    }
    void sameValueCreatesNoRecord() { const auto r = set(1); QVERIFY(r); QCOMPARE(r.value, 0); QVERIFY(b->history().isEmpty()); QCOMPARE(store.writes, 0); }
    void unreadableMeansUntouched() { store.failRead = true; QVERIFY(!set(2)); QCOMPARE(store.writes, 0); QVERIFY(b->history().isEmpty()); }
    void failedWrite() {
        store.failWrite = true;
        QCOMPARE(set(2).result.code, Result::Code::AccessDenied);
        QCOMPARE(store.v["a"], val(1));
        QVERIFY(b->active().isEmpty());
        QCOMPARE(b->history().first().state, ChangeRecord::Failed);
    }
    void ignoredWriteIsReported() { store.ignoreWrite = true; QVERIFY(!set(2)); QVERIFY(b->active().isEmpty()); }
    void partialWriteIsRolledBack() { store.partial = true; QVERIFY(!set(2)); QCOMPARE(store.v["a"], val(1)); }
    void foreignChangeIsConflict() {
        const auto r = set(2);
        store.v["a"] = val(7);
        QCOMPARE(b->revert(r.value).code, Result::Code::Conflict);
        QCOMPARE(store.v["a"], val(7));
        QVERIFY(b->revert(r.value, true));
        QCOMPARE(store.v["a"], val(1));
    }
    void sessionRevertsNewestFirst() {
        QVERIFY(set(2, "s1")); QVERIFY(set(3, "s1")); QVERIFY(set(6, "s1", false, "b")); QVERIFY(set(4, "s2"));
        QVERIFY(b->revert(b->active().first().id));
        const auto s = b->revertSession("s1");
        QCOMPARE(s.reverted, 3);
        QVERIFY(s.problems.isEmpty());
        QCOMPARE(store.v["a"], val(1));
        QCOMPARE(store.v["b"], val(5));
    }
    void restartRestoresTemporaryOnly() {
        QVERIFY(set(2, "g", true)); QVERIFY(set(6, "p", false, "b"));
        b.reset(); db.reset(); open();                       // Neustart
        QCOMPARE(b->recover().reverted, 1);
        QCOMPARE(store.v["a"], val(1));
        QCOMPARE(store.v["b"], val(6));
        QCOMPARE(b->active().size(), 1);
        QVERIFY(b->revert(b->active().first().id));          // auch danach noch rueckgaengig machbar
        QCOMPARE(store.v["b"], val(5));
    }
    void interruptedChange() {
        // Absturz zwischen Sichern und Schreiben sowie zwischen Schreiben und Bestaetigen
        const QString sql = "INSERT INTO changes(session,module,kind,target,description,old_value,new_value,created,state,temporary) VALUES('s','T','fake',?,'d',?,?,0,0,0)";
        QVERIFY(db->exec(sql, {"a", "{\"x\":1}", "{\"x\":2}"}));
        QVERIFY(db->exec(sql, {"b", "{\"x\":4}", "{\"x\":5}"}));
        b->recover();
        const auto act = b->active();
        QCOMPARE(act.size(), 1);
        QCOMPARE(act[0].target, QString("b"));
        QVERIFY(b->revert(act[0].id));
        QCOMPARE(store.v["b"], val(4));
    }
    void temporaryKeepsUserChoice() {
        QVERIFY(set(2, "g", true));
        store.v["a"] = val(8);
        QVERIFY(b->revertSession("g").problems.isEmpty());
        QCOMPARE(store.v["a"], val(8));
        QVERIFY(b->active().isEmpty());
    }
    void vanishedTarget() { QVERIFY(set(2, "g", true)); store.v.remove("a"); QCOMPARE(b->revertSession("g").reverted, 1); QCOMPARE(b->history().first().state, ChangeRecord::Obsolete); }
    void unknownKind() { QCOMPARE(b->apply({"s", "T", "nix", "t", "d", val(1), false}).result.code, Result::Code::NotAllowed); }

    void realProcessPriority() {
        QProcess p;
        p.start("ping", {"-n", "30", "127.0.0.1"});
        QVERIFY(p.waitForStarted());
        const quint32 pid = quint32(p.processId());
        const auto cls = [&] { const auto h = win::makeHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)); return GetPriorityClass(h.get()); };
        const DWORD before = cls();
        const QString target = ProcessPriorityHandler::makeTarget(pid, win::processCreationTime(pid), "ping.exe");
        QVERIFY(b->apply({"g", "Gaming", "priority", target, "d", ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal), true}));
        QCOMPARE(cls(), DWORD(BELOW_NORMAL_PRIORITY_CLASS));
        QCOMPARE(b->revertSession("g").reverted, 1);
        QCOMPARE(cls(), before);
        QVERIFY(b->apply({"g", "Gaming", "priority", target, "d", ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal), true}));
        p.kill();
        p.waitForFinished();
        QCOMPARE(b->revertSession("g").reverted, 1);   // beendeter Prozess ist kein Problem
        // Falsche Erstellzeit: wiederverwendete PID wird nicht angefasst
        QVERIFY(!b->apply({"g", "Gaming", "priority", ProcessPriorityHandler::makeTarget(GetCurrentProcessId(), 123, "x.exe"), "d",
                           ProcessPriorityHandler::level(ProcessPriorityHandler::BelowNormal), true}));
    }
    void realRegistryValue() {
        // Eigener, sonst ungenutzter Name unter StartupApproved
        const QString t = RegistryValueHandler::makeTarget("HKCU", "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run", "TitanBoostUnitTest");
        RegistryValueHandler h;
        QVERIFY(h.write(t, RegistryValueHandler::absent()));
        const auto r = b->apply({"s", "Autostart", "registry", t, "d", RegistryValueHandler::binary(QByteArray(12, 3)), false});
        QVERIFY2(r, qPrintable(r.result.message));
        QCOMPARE(h.read(t).value, RegistryValueHandler::binary(QByteArray(12, 3)));
        QVERIFY(b->revert(r.value));
        QCOMPARE(h.read(t).value, RegistryValueHandler::absent());
    }
    void storesBenchmarksAndSessions() {
        BenchmarkEngine e(*db);
        BenchmarkRun run{0, "Vorher", QDateTime::currentDateTime(), {{"k", "Name", "MB/s", true, 12.5, 1.5}}, {"Notiz"}};
        QVERIFY(e.save(run) > 0);
        const auto l = e.list();
        QCOMPARE(l.size(), 1);
        QCOMPARE(l[0].metrics[0].value, 12.5);
        QCOMPARE(l[0].notes, QStringList{"Notiz"});
        SessionRecorder rec(*db);
        rec.start("Kurz", false);
        rec.add({}, {16.f});
        QCOMPARE(rec.finish(), 0);   // unter 10 Sekunden
        QVERIFY(rec.list().isEmpty());
    }
};
QTEST_GUILESS_MAIN(TestBackup)
#include "test_backup.moc"
