#include "titan/core/Updater.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtConcurrent>
#include <QTemporaryDir>
#include <QtTest>
using namespace titan;

/// Kleiner Webserver, der sich wie die GitHub-Releases verhaelt, samt Weiterleitung.
class Server : public QTcpServer {
public:
    QMap<QString, QByteArray> files;
    Server() {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            auto* s = nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                const QString path = QString::fromLatin1(s->readAll()).section(' ', 1, 1);
                if (path.startsWith("/latest/")) s->write("HTTP/1.1 302 Found\r\nLocation: /real" + path.toLatin1() + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                else if (const auto k = QString(path).remove("/real"); files.contains(k)) s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(files[k].size()) + "\r\nConnection: close\r\n\r\n" + files[k]);
                else s->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                s->disconnectFromHost();
            });
        });
    }
    QString url() const { return QString("http://127.0.0.1:%1").arg(serverPort()); }
};

class TestUpdate : public QObject {
    Q_OBJECT
    signature::KeyPair k = signature::generate(), other = signature::generate();
    static QByteArray manifest(const QString& v, const QByteArray& exe) {
        return QJsonDocument(QJsonObject{{"version", v}, {"size", exe.size()}, {"notes", "Neu"}, {"sha256", QString::fromLatin1(QCryptographicHash::hash(exe, QCryptographicHash::Sha256).toHex())}}).toJson();
    }
    void publish(Server& s, const QString& v, const QByteArray& exe, const QByteArray& priv) {
        const auto m = manifest(v, exe);
        s.files["/latest/download/update.json"] = m;
        s.files["/latest/download/update.json.sig"] = signature::sign(m, priv).toBase64() + "\n";
        s.files["/download/v" + v + "/TitanBoost-" + v + "-Setup.exe"] = exe;
    }
private slots:
    void signatures() {
        const QByteArray d = "Daten";
        const auto s = signature::sign(d, k.priv);
        QCOMPARE(s.size(), 64);
        QVERIFY(signature::verify(d, s, k.pub));
        QVERIFY(!signature::verify("daten", s, k.pub));
        QVERIFY(!signature::verify(d, s, other.pub));
        QVERIFY(!signature::verify(d, {}, k.pub));
        QVERIFY(!signature::verify(d, s, {}));
    }
    void versions() {
        const auto test = [&](const QString& v, const QString& cur) { const auto m = manifest(v, "x"); return Updater::parse(m, signature::sign(m, k.priv), k.pub, cur); };
        QVERIFY(test("1.10.0", "1.9.9").value);
        QVERIFY(test("1.4.0", "1.4.0") && !test("1.4.0", "1.4.0").value);
        QVERIFY(test("1.3.0", "1.4.0") && !test("1.3.0", "1.4.0").value);   // kein Zurueckstufen
        for (const char* v : {"", "1.5", "../../x", "1.5.0/../x", "1.5.0\n"}) QVERIFY2(!test(v, "1.0.0"), v);
    }
    void findsUpdateAndRejectsForgery() {
        Server s;
        QTemporaryDir d;
        Updater u(s.url(), k.pub, "1.4.0", d.path());
        QSignalSpy found(&u, &Updater::found);
        const auto check = [&] { u.check(); return QTest::qWaitFor([&] { return u.state() != Updater::Checking; }, 15000); };
        QVERIFY(check());
        QCOMPARE(u.state(), Updater::Failed);   // 404: noch nichts veroeffentlicht
        publish(s, "1.4.0", "exe", k.priv);
        QVERIFY(check());
        QCOMPARE(u.state(), Updater::UpToDate);
        publish(s, "1.5.0", "exe", k.priv);
        QVERIFY(check() && check());
        QCOMPARE(u.state(), Updater::Available);
        QCOMPARE(u.available()->version, QString("1.5.0"));
        QCOMPARE(found.count(), 1);   // nur einmal melden
        publish(s, "1.6.0", "boese", other.priv);
        QVERIFY(check());
        QCOMPARE(u.state(), Updater::Failed);
        QVERIFY(!u.available());
        QVERIFY(!Updater("", k.pub, "1.4.0", d.path()).configured());
    }
    void downloadChecksContent() {
        Server s;
        QTemporaryDir d;
        const QByteArray exe(300000, 'x');
        const auto m = manifest("1.5.0", exe);
        const auto info = *Updater::parse(m, signature::sign(m, k.priv), k.pub, "1.0.0").value;
        std::atomic_bool cancel{false};
        std::atomic_int pct{0};
        const auto get = [&](const QByteArray& body) { s.files["/x"] = body; return QtConcurrent::run([&] { return Updater::download(s.url() + "/x", info, d.path(), cancel, pct); }); };
        for (const QByteArray& bad : {QByteArray(300000, 'y'), QByteArray(299999, 'x'), QByteArray(300001, 'x')}) {
            auto f = get(bad);
            QTRY_VERIFY(f.isFinished());
            QVERIFY(!f.result());
            QVERIFY(QDir(d.path()).isEmpty());
        }
        auto f = get(exe);
        QTRY_VERIFY(f.isFinished());
        QVERIFY(f.result());
        QCOMPARE(pct.load(), 100);
        QVERIFY(QFile::exists(f.result().value));
        // Nach dem Laden ausgetauscht: darf nicht starten.
        { QFile x(f.result().value); QVERIFY(x.open(QIODevice::WriteOnly)); x.write("anders"); }
        QVERIFY(!Updater::launch(f.result().value, info));
        for (const char* bad : {"http://example.com/x", "file:///C:/x", "ftp://127.0.0.1/x"}) QVERIFY(!Updater::download(bad, info, d.path(), cancel, pct));
    }
};
QTEST_GUILESS_MAIN(TestUpdate)
#include "test_update.moc"
