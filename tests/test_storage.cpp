#include "titan/optimization/StorageTree.h"
#include "titan/platform/WinUtil.h"
#include "titan/ui/StorageModel.h"
#include <QAbstractItemModelTester>
#include <QDirIterator>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

class TestStorage : public QObject {
    Q_OBJECT
    static void make(const QString& path, int size, char fill = 'x') {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(QByteArray(size, fill)), qint64(size));
    }
    static quint32 find(const StorageTree& t, const QString& name) { for (quint32 i = 0; i < t.size(); ++i) if (t.name(i) == name) return i; return 0; }
    StorageTree::Progress pr;
private slots:
    void init() { pr.cancel = false; pr.files = 0; pr.bytes = 0; }
    void sizesAndSort() {
        QTemporaryDir d;
        make(d.path() + "/a/gross.bin", 300000);
        make(d.path() + "/a/tief/unten/mittel.BIN", 200000);
        for (int i = 0; i < 5; ++i) make(d.path() + QString("/a/klein%1.txt").arg(i), 1000);
        make(d.path() + "/b/einzeln.dat", 400000);
        QVERIFY(QDir().mkpath(d.path() + "/leer"));
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(d.path() + "/b/link"), QDir::toNativeSeparators(d.path() + "/a")}), 0);
        const auto t = StorageTree::scan(d.path(), pr);
        QVERIFY(t);
        QDir().rmdir(d.path() + "/b/link");
        QCOMPARE(t->node(0).size, 905000ull);   // Verknuepfung zaehlt nicht doppelt
        QCOMPARE(t->node(0).files, 8u);
        QCOMPARE(pr.files.load(), 8ull);
        QCOMPARE(t->node(0).count, 3u);
        QCOMPARE(t->name(t->child(0, 0)), QString("a"));
        QCOMPARE(t->name(t->child(0, 2)), QString("leer"));
        QCOMPARE(t->types()["bin"].bytes, 500000ull);
        QCOMPARE(t->types()["txt"].files, 5ull);
        const quint32 a = find(*t, "a");
        QCOMPARE(t->node(a).count, 3u);   // gross.bin, tief und die zusammengefassten kleinen Dateien
        QCOMPARE(t->path(find(*t, "mittel.BIN")), QDir::toNativeSeparators(d.path() + "/a/tief/unten/mittel.BIN"));
        t->sort(StorageTree::ByName, false);
        QCOMPARE(t->name(t->child(0, 1)), QString("b"));
        for (quint32 r = 0; r < 3; ++r) QCOMPARE(t->row(t->child(0, r)), r);
        auto big = t->largestFiles(2);
        QCOMPARE(t->name(big[0]), QString("einzeln.dat"));
        t->remove(find(*t, "tief"));
        QCOMPARE(t->node(0).size, 705000ull);
        QCOMPARE(t->node(a).files, 6u);
        QCOMPARE(t->node(a).count, 2u);
        QCOMPARE(t->largestFiles(10).size(), size_t(2));
        t->remove(find(*t, "tief"));   // zweimal schadet nicht
        QCOMPARE(t->node(0).size, 705000ull);
    }
    /// Nur auf Wunsch: TITAN_SCAN="C:/;12" misst einen Ordner mit 12 Threads.
    void measureFolder() {
        const QStringList a = qEnvironmentVariable("TITAN_SCAN").split(';');
        if (a.size() < 2) return;
        QElapsedTimer t;
        t.start();
        const auto tree = StorageTree::scan(a[0], pr, a[1].toInt());
        QVERIFY(tree);
        const auto scan = t.restart();
        tree->sort(StorageTree::ByName, false);
        qInfo().noquote() << a[1] << "Threads:" << scan << "ms, Sortieren" << t.elapsed() << "ms," << tree->node(0).files << "Dateien," << tree->node(0).size / 1e9 << "GB," << tree->size() << "Knoten," << tree->denied() << "gesperrt";
    }
    void modelStaysConsistent() {
        QTemporaryDir d;
        for (const char* f : {"a/1.bin", "a/b/2.bin", "a/b/3.bin", "c/4.bin", "5.bin"}) make(d.path() + "/" + f, 150000 + int(strlen(f)) * 1000);
        make(d.path() + "/a/klein.txt", 10);
        ui::TreeModel m;
        QAbstractItemModelTester check(&m, QAbstractItemModelTester::FailureReportingMode::QtTest);
        const auto t = StorageTree::scan(d.path(), pr);
        m.setTree(t);
        QCOMPARE(m.rowCount(), 1);
        const auto root = m.index(0, 0);
        QCOMPARE(m.rowCount(root), 3);
        const QPersistentModelIndex c = [&] { for (int r = 0; r < 3; ++r) if (m.index(r, 0, root).data() == "c") return m.index(r, 0, root); return QModelIndex(); }();
        QVERIFY(c.isValid());
        for (int col : {0, 1, 3, 4}) for (auto o : {Qt::AscendingOrder, Qt::DescendingOrder}) { m.sort(col, o); QCOMPARE(c.data().toString(), QString("c")); }
        QSignalSpy gone(&m, &QAbstractItemModel::rowsRemoved);
        m.remove(find(*t, "2.bin"));
        m.remove(find(*t, "a"));
        QCOMPARE(gone.count(), 2);
        QCOMPARE(m.rowCount(root), 2);
        QCOMPARE(c.data().toString(), QString("c"));
        m.remove(find(*t, "c"));
        QVERIFY(!c.isValid());
        QCOMPARE(m.rowCount(root), 1);
        m.setTree(nullptr);
        QCOMPARE(m.rowCount(), 0);
    }
    void cancelAndInvalid() {
        QVERIFY(!StorageTree::scan("C:/gibt/es/nicht", pr));
        QVERIFY(!StorageTree::scan("//server/share", pr));
        pr.cancel = true;
        QVERIFY(!StorageTree::scan(QDir::tempPath(), pr));
    }
    void protectedPaths() {
        using S = QStandardPaths;
        const QString home = S::writableLocation(S::HomeLocation), w = win::windowsDir();
        for (const QString& p : QStringList{"C:/", "C:", w, w + "/System32", w + "/Temp", "C:/Program Files", "C:/Program Files/x", "C:/Program Files (x86)", "C:/ProgramData", "D:/Program Files/x",
                 "C:/pagefile.sys", "C:/System Volume Information", "C:/$Recycle.Bin", "C:/Users", home, home + "/AppData", home + "/AppData/Local", home + "/AppData/Roaming/Microsoft/x",
                 home + "/AppData/Local/Programs/x", home + "/NTUSER.DAT", S::writableLocation(S::DocumentsLocation), S::writableLocation(S::DownloadLocation), S::writableLocation(S::DesktopLocation),
                 QCoreApplication::applicationDirPath(), QCoreApplication::applicationFilePath(), home + "/../../Windows", "//server/share/x", "relativ", ""})
            QVERIFY2(!storage::blockReason(p).isEmpty(), qPrintable(p));
        QTemporaryDir d;
        make(d.path() + "/x/datei.txt", 10);
        QVERIFY2(storage::blockReason(d.path() + "/x").isEmpty(), qPrintable(storage::blockReason(d.path() + "/x")));
        QVERIFY(storage::blockReason(d.path() + "/x/datei.txt").isEmpty());
        // Ein Umweg ueber eine Junction darf den Schutz nicht aushebeln.
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(d.path() + "/umweg"), QDir::toNativeSeparators(w)}), 0);
        QVERIFY(!storage::blockReason(d.path() + "/umweg").isEmpty());
        QVERIFY(!storage::blockReason(d.path() + "/umweg/System32").isEmpty());
        QVERIFY(!storage::targetReason(d.path() + "/umweg").isEmpty());
        QDir().rmdir(d.path() + "/umweg");
        QVERIFY(!storage::targetReason(w).isEmpty() && !storage::targetReason("C:/Program Files").isEmpty());
        QVERIFY(storage::targetReason(d.path()).isEmpty());
        // Ein gesperrter Eintrag stoppt den ganzen Auftrag.
        const auto o = storage::recycle({d.path() + "/x", "C:/pagefile.sys"}, nullptr, true);
        QVERIFY(!o.result && o.done.isEmpty());
        QVERIFY(QFile::exists(d.path() + "/x/datei.txt"));
    }
    void moves() {
        QTemporaryDir d;
        make(d.path() + "/von/ordner/a.txt", 100);
        make(d.path() + "/von/b.txt", 50);
        QVERIFY(QDir().mkpath(d.path() + "/nach"));
        QVERIFY(!storage::move({d.path() + "/von/b.txt"}, d.path() + "/von", nullptr, true).result);
        QVERIFY(!storage::move({d.path() + "/von"}, d.path() + "/von/ordner", nullptr, true).result);
        const auto o = storage::move({d.path() + "/von/ordner", d.path() + "/von/b.txt"}, d.path() + "/nach", nullptr, true);
        QVERIFY2(o.result, qPrintable(o.result.message));
        QCOMPARE(o.done.size(), 2);
        QVERIFY(QFile::exists(d.path() + "/nach/ordner/a.txt") && QFile::exists(d.path() + "/nach/b.txt") && !QFile::exists(d.path() + "/von/b.txt"));
    }
    void recyclesRestorable() {
        QTemporaryDir d;
        const QString f = d.path() + "/titan-papierkorbtest.txt";
        const QByteArray content = QByteArray("titan-boost-test ") + d.path().toUtf8();
        make(f, 1);
        { QFile x(f); QVERIFY(x.open(QIODevice::WriteOnly)); x.write(content); }
        const auto o = storage::recycle({f}, nullptr, true);
        QVERIFY2(o.result, qPrintable(o.result.message));
        QVERIFY(!QFile::exists(f));
        // Nur die eigene Testdatei im Papierkorb suchen, pruefen und wieder entfernen.
        QString found;
        QDirIterator it(QDir::tempPath().left(2) + "/$Recycle.Bin", {"$R*.txt"}, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext() && found.isEmpty()) { QFile x(it.next()); if (x.size() == content.size() && x.open(QIODevice::ReadOnly) && x.readAll() == content) found = x.fileName(); }
        QVERIFY(!found.isEmpty());
        QVERIFY(QFile::remove(found));
        QFile::remove(QString(found).replace(found.lastIndexOf("$R"), 2, "$I"));
    }
};
QTEST_MAIN(TestStorage)
#include "test_storage.moc"
