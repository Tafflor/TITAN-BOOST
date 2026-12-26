#include "titan/optimization/DiskCleaner.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

class TestCleaner : public QObject {
    Q_OBJECT
    static void make(const QString& path, int size, bool old) {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(size, 'x'));
        f.close();
        if (!old) return;
        FILETIME now, t;
        GetSystemTimeAsFileTime(&now);
        const quint64 v = ((quint64(now.dwHighDateTime) << 32) | now.dwLowDateTime) - 72ull * 3600 * 10000000;
        t.dwLowDateTime = DWORD(v); t.dwHighDateTime = DWORD(v >> 32);
        const auto h = win::makeHandle(CreateFileW(win::w(path), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr));
        QVERIFY(SetFileTime(h.get(), &t, nullptr, &t));
    }
    std::atomic_bool cancel{false};
private slots:
    void rootRules() {
        using S = QStandardPaths;
        const QString home = S::writableLocation(S::HomeLocation);
        for (const QString& p : QStringList{"C:/", "C:/Temp", "", "relativ/temp", home, "C:/Users", win::windowsDir(), win::windowsDir() + "/System32",
                 win::windowsDir() + "/System32/Temp", S::writableLocation(S::DownloadLocation), S::writableLocation(S::DocumentsLocation) + "/Temp",
                 S::writableLocation(S::DesktopLocation) + "/x/Temp", home + "/AppData/Local", home + "/AppData/Local/Temp/..", "//server/share/temp"})
            QVERIFY2(!DiskCleaner::isSafeRoot(p), qPrintable(p));
        QVERIFY(DiskCleaner::isSafeRoot(home + "/AppData/Local/Temp"));
        QVERIFY(DiskCleaner::isSafeRoot(win::windowsDir() + "/Temp"));
    }
    void defaultsAreSafe() {
        QStringList bins;
        for (const auto& c : DiskCleaner::defaultCategories()) {
            QVERIFY2(c.drive.size() == 2 && c.drive[1] == ':', qPrintable(c.name));
            for (const auto& r : c.roots) {
                QVERIFY2(DiskCleaner::isSafeRoot(r), qPrintable(r));
                QVERIFY2(r.startsWith(c.drive, Qt::CaseInsensitive), qPrintable(r));
            }
            if (c.recycleBin) { QVERIFY(!c.recommended); bins << c.drive; }
        }
        for (const auto& v : readVolumes()) QCOMPARE(bins.count(v.root.left(2).toUpper()), 1);
    }
    void splitsByDrive() {
        CleanCategory c{"s", "Shader", "", {"C:/a/x/Temp", "d:/lib/steamapps/shadercache", "D:\\lib2\\steamapps\\shadercache", "C:/A/x/temp"}, 24, false};
        c.blockedBy = {"steam.exe"};
        const auto l = DiskCleaner::splitByDrive({c});
        QCOMPARE(l.size(), 2);
        QCOMPARE(l[0].drive, QString("C:"));
        QCOMPARE(l[0].roots.size(), 1);
        QCOMPARE(l[1].drive, QString("D:"));
        QCOMPARE(l[1].roots.size(), 2);
        QVERIFY(!l[1].recommended && l[1].blockedBy == c.blockedBy);
    }
    void shaderCacheSparesGame() {
        QTemporaryDir d;
        const QString apps = d.path() + "/steamapps";
        make(apps + "/shadercache/1/a.bin", 400, true);
        make(apps + "/common/Spiel/spiel.exe", 900, true);
        QVERIFY(!DiskCleaner::isSafeRoot(apps));
        QVERIFY(!DiskCleaner::isSafeRoot(apps + "/common"));
        const auto cats = DiskCleaner::scan({CleanCategory{"t", "Test", "", {apps + "/shadercache"}}}, cancel);
        QCOMPARE(DiskCleaner::clean(cats, cancel).bytes, 400ull);
        QVERIFY(!QFile::exists(apps + "/shadercache/1/a.bin"));
        QVERIFY(QFile::exists(apps + "/common/Spiel/spiel.exe"));
    }
    void binWithoutDriveDoesNothing() {
        // Ohne Laufwerksangabe wuerde Windows die Papierkoerbe aller Laufwerke leeren.
        CleanCategory c{"recycle", "Papierkorb", "", {}, 0, false, true};
        c.fileCount = 5;
        const auto r = DiskCleaner::clean({c}, cancel);
        QCOMPARE(r.files, 0ull);
        QCOMPARE(DiskCleaner::scan({c}, cancel)[0].fileCount, 0ull);
    }
    void deletesOnlyScannedOldFiles() {
        QTemporaryDir d;
        const QString root = d.path() + "/Temp", outside = d.path() + "/wichtig";
        make(root + "/alt.tmp", 1000, true);
        make(root + "/sub/alt2.tmp", 500, true);
        make(root + "/neu.tmp", 700, false);
        make(root + "/offen.tmp", 300, true);
        make(outside + "/dokument.txt", 100, true);
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(root + "/link"), QDir::toNativeSeparators(outside)}), 0);
        QFile open(root + "/offen.tmp");
        QVERIFY(open.open(QIODevice::ReadOnly));

        QList<CleanCategory> cats{CleanCategory{"t", "Test", "", {root}}};
        cats = DiskCleaner::scan(cats, cancel);
        QCOMPARE(cats[0].fileCount, 3ull);
        QCOMPARE(cats[0].bytes, 1800ull);
        make(root + "/spaeter.tmp", 50, true);   // nach der Analyse entstanden, also nicht angezeigt
        const auto r = DiskCleaner::clean(cats, cancel);
        QCOMPARE(r.files, 2ull);
        QCOMPARE(r.bytes, 1500ull);
        QCOMPARE(r.skipped, 1ull);
        QVERIFY(!QFile::exists(root + "/alt.tmp"));
        QVERIFY(QFile::exists(root + "/neu.tmp"));
        QVERIFY(QFile::exists(root + "/offen.tmp"));
        QVERIFY(QFile::exists(root + "/spaeter.tmp"));
        QVERIFY(QFile::exists(outside + "/dokument.txt"));
        open.close();
        QDir().rmdir(root + "/link");
    }
    void swappedFolderIsNotFollowed() {
        QTemporaryDir d;
        const QString root = d.path() + "/Temp", outside = d.path() + "/wichtig";
        make(root + "/sub/datei.txt", 100, true);
        make(outside + "/datei.txt", 100, true);
        auto cats = DiskCleaner::scan({CleanCategory{"t", "Test", "", {root}}}, cancel);
        QCOMPARE(cats[0].fileCount, 1ull);
        QVERIFY(QDir(root + "/sub").removeRecursively());
        QCOMPARE(QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(root + "/sub"), QDir::toNativeSeparators(outside)}), 0);
        QCOMPARE(DiskCleaner::clean(cats, cancel).files, 0ull);
        QVERIFY(QFile::exists(outside + "/datei.txt"));
        QDir().rmdir(root + "/sub");
    }
    void unsafeRootIsSkipped() {
        QTemporaryDir d;
        make(d.path() + "/daten/a.txt", 10, true);
        auto cats = DiskCleaner::scan({CleanCategory{"t", "Test", "", {d.path() + "/daten"}}}, cancel);
        QCOMPARE(cats[0].fileCount, 0ull);
        cats[0].files.push_back({d.path() + "/daten/a.txt", 10});
        QCOMPARE(DiskCleaner::clean(cats, cancel).files, 0ull);
        QVERIFY(QFile::exists(d.path() + "/daten/a.txt"));
    }
};
QTEST_GUILESS_MAIN(TestCleaner)
#include "test_cleaner.moc"
