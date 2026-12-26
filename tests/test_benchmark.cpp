#include "titan/benchmark/BenchmarkEngine.h"
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

class TestBenchmark : public QObject {
    Q_OBJECT
private slots:
    void fullRun() {
        QTemporaryDir d;
        Database db(d.path() + "/t.db");
        QVERIFY(db.open());
        BenchmarkEngine e(db);
        std::atomic_bool cancel{false};
        int last = -1;
        const auto r = e.run("Test", cancel, [&](int p, const QString&) { QVERIFY(p >= last); last = p; });
        QCOMPARE(last, 100);
        QMap<QString, Metric> m;
        for (const auto& x : r.metrics) { m[x.key] = x; qInfo().noquote() << x.name << x.value << x.unit << "±" << x.spreadPercent << "%"; }
        qInfo() << r.notes;
        QVERIFY(m["cpu_int_n"].value > m["cpu_int_1"].value);
        QVERIFY(m["cpu_fp_n"].value > m["cpu_fp_1"].value);
        QVERIFY(m["ram_latency"].value > 20 && m["ram_latency"].value < 500);
        QVERIFY(m["ram_copy"].value > 1 && m["ram_copy"].value < 200);
    }
    void cancelled() {
        QTemporaryDir d;
        Database db(d.path() + "/t.db");
        std::atomic_bool cancel{true};
        QVERIFY(BenchmarkEngine(db).run("x", cancel, [](int, const QString&) {}).metrics.isEmpty());
    }
};
QTEST_GUILESS_MAIN(TestBenchmark)
#include "test_benchmark.moc"
