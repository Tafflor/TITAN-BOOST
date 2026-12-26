// Nur fuer den Herausgeber: erzeugt den Signaturschluessel und signiert Updates.
//   titan_release keygen <Schluesseldatei> <update_key.inc>
//   titan_release sign   <Schluesseldatei> <Setup.exe> <Version> <changelog.txt> <changelog_en.txt> <Zielordner>
#include "titan/core/Changelog.h"
#include "titan/core/Updater.h"
#include "titan/platform/WinUtil.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <dpapi.h>
using namespace titan;

static int fail(const char* m) { fprintf(stderr, "FEHLER: %s\n", m); return 1; }
static QByteArray read(const QString& p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
static bool write(const QString& p, const QByteArray& d) { QFile f(p); return f.open(QIODevice::WriteOnly) && f.write(d) == d.size(); }
/// DPAPI bindet den Schluessel an dieses Windows-Konto.
static QByteArray protect(QByteArray in, bool on) {
    DATA_BLOB i{DWORD(in.size()), reinterpret_cast<BYTE*>(in.data())}, o{};
    if (!(on ? CryptProtectData(&i, L"TITAN BOOST Updates", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &o)
             : CryptUnprotectData(&i, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &o))) return {};
    const QByteArray r(reinterpret_cast<char*>(o.pbData), qsizetype(o.cbData));
    LocalFree(o.pbData);
    return r;
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto a = app.arguments();
    if (a.value(1) == "keygen" && a.size() == 4) {
        if (QFile::exists(a[2])) return fail("Der Schluessel existiert schon. Ein neuer wuerde alle verteilten Versionen vom Update abschneiden.");
        const auto k = signature::generate();
        QDir().mkpath(QFileInfo(a[2]).path());
        if (k.priv.isEmpty() || !write(a[2], protect(k.priv, true)) || !write(a[3], "\"" + k.pub.toBase64() + "\"\n")) return fail("Schluessel nicht gespeichert.");
        puts("Schluessel erzeugt.");
        return 0;
    }
    if (a.value(1) == "sign" && a.size() == 8) {
        const QByteArray setup = read(a[3]), priv = protect(read(a[2]), false);
        if (setup.isEmpty()) return fail("Setup nicht gefunden.");
        if (priv.isEmpty()) return fail("Signaturschluessel nicht lesbar. Er gehoert zu dem Windows-Konto, das ihn erzeugt hat.");
        const auto log = parseChangelog(QString::fromUtf8(read(a[5]))), en = parseChangelog(QString::fromUtf8(read(a[6])));
        if (log.isEmpty() || log[0].version != a[4] || log[0].items.isEmpty()) return fail("Oben in changelog.txt fehlen die Neuheiten dieser Version.");
        if (en.isEmpty() || en[0].version != a[4] || en[0].items.size() != log[0].items.size()) return fail("In changelog_en.txt fehlen die Neuheiten dieser Version.");
        const QByteArray m = QJsonDocument(QJsonObject{{"version", a[4]}, {"size", setup.size()}, {"notes", "• " + log[0].items.join("\n• ")}, {"notesEn", "• " + en[0].items.join("\n• ")},
            {"sha256", QString::fromLatin1(QCryptographicHash::hash(setup, QCryptographicHash::Sha256).toHex())}}).toJson();
        const QByteArray sig = signature::sign(m, priv);
        if (!Updater::parse(m, sig, Updater::defaultKey(), "0.0.0")) return fail("Der Schluessel passt nicht zu resources/update_key.inc.");
        const QString out = a[7];
        QDir().mkpath(out);
        const QString exe = out + "/" + "TitanBoost-" + a[4] + "-Setup.exe";
        if (!write(exe, setup) || !write(out + "/update.json", m) || !write(out + "/update.json.sig", sig.toBase64() + "\n")) return fail("Ausgabe nicht gespeichert.");
        puts("Update signiert.");
        return 0;
    }
    return fail("Aufruf: keygen <Schluessel> <inc> | sign <Schluessel> <Setup> <Version> <Changelog> <Changelog englisch> <Ziel>");
}
