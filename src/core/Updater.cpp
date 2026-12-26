#include "titan/core/Language.h"
#include "titan/core/Updater.h"
#include "titan/core/Async.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QVersionNumber>
#include <bcrypt.h>
#include <winhttp.h>

namespace titan {
namespace signature {
namespace {
struct Alg { BCRYPT_ALG_HANDLE h = nullptr; Alg() { BCryptOpenAlgorithmProvider(&h, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0); } ~Alg() { if (h) BCryptCloseAlgorithmProvider(h, 0); } };
struct Key { BCRYPT_KEY_HANDLE h = nullptr; ~Key() { if (h) BCryptDestroyKey(h); } };
QByteArray blob(BCRYPT_KEY_HANDLE k, LPCWSTR type) {
    ULONG n = 0;
    if (BCryptExportKey(k, nullptr, type, nullptr, 0, &n, 0) < 0) return {};
    QByteArray b(qsizetype(n), 0);
    return BCryptExportKey(k, nullptr, type, PUCHAR(b.data()), n, &n, 0) < 0 ? QByteArray() : b;
}
QByteArray digest(const QByteArray& d) { return QCryptographicHash::hash(d, QCryptographicHash::Sha256); }
}
KeyPair generate() {
    Alg a;
    Key k;
    if (!a.h || BCryptGenerateKeyPair(a.h, &k.h, 256, 0) < 0 || BCryptFinalizeKeyPair(k.h, 0) < 0) return {};
    return {blob(k.h, BCRYPT_ECCPRIVATE_BLOB), blob(k.h, BCRYPT_ECCPUBLIC_BLOB)};
}
QByteArray sign(const QByteArray& data, const QByteArray& priv) {
    Alg a;
    Key k;
    QByteArray h = digest(data), s(64, 0);
    ULONG n = 0;
    if (!a.h || BCryptImportKeyPair(a.h, nullptr, BCRYPT_ECCPRIVATE_BLOB, &k.h, PUCHAR(priv.data()), ULONG(priv.size()), 0) < 0
        || BCryptSignHash(k.h, nullptr, PUCHAR(h.data()), ULONG(h.size()), PUCHAR(s.data()), ULONG(s.size()), &n, 0) < 0 || n != 64) return {};
    return s;
}
bool verify(const QByteArray& data, const QByteArray& sig, const QByteArray& pub) {
    Alg a;
    Key k;
    QByteArray h = digest(data);
    return a.h && sig.size() == 64 && BCryptImportKeyPair(a.h, nullptr, BCRYPT_ECCPUBLIC_BLOB, &k.h, PUCHAR(pub.data()), ULONG(pub.size()), 0) >= 0
        && BCryptVerifySignature(k.h, nullptr, PUCHAR(h.data()), ULONG(h.size()), PUCHAR(sig.data()), ULONG(sig.size()), 0) == 0;
}
} // namespace signature

namespace {
constexpr char kPublicKey[] =
#include "update_key.inc"
;
struct Http { HINTERNET h = nullptr; ~Http() { if (h) WinHttpCloseHandle(h); } };

/// GET mit Weiterleitungen. Unverschluesselt nur zum eigenen Rechner, das brauchen die Tests.
Result fetch(const QString& address, qint64 limit, const std::atomic_bool& cancel, const std::function<bool(const char*, qint64)>& sink) {
    const QUrl url(address);
    const bool tls = url.scheme() == "https";
    if (!tls && !(url.scheme() == "http" && url.host() == "127.0.0.1")) return Result::fail(tx("Ungültige Update-Adresse."));
    const QString agent = "TitanBoost", host = url.host(), path = url.path(QUrl::FullyEncoded);
    Http session, con, req;
    session.h = WinHttpOpen(win::w(agent), tls ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
    if (session.h) WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 20000);
    if (session.h) con.h = WinHttpConnect(session.h, win::w(host), INTERNET_PORT(url.port(tls ? 443 : 80)), 0);
    if (con.h) req.h = WinHttpOpenRequest(con.h, L"GET", win::w(path), nullptr, nullptr, nullptr, WINHTTP_FLAG_REFRESH | (tls ? WINHTTP_FLAG_SECURE : 0));
    if (!req.h || !WinHttpSendRequest(req.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(req.h, nullptr))
        return Result::fail(tx("Der Update-Server ist nicht erreichbar. Prüfe deine Internetverbindung."));
    DWORD status = 0, n = sizeof status;
    WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &n, nullptr);
    if (status == 404) return Result::fail(tx("Es ist noch keine Version veröffentlicht."), Result::Code::NotFound);
    if (status != 200) return Result::fail(QString(tx("Der Update-Server meldet Fehler %1.")).arg(status));
    std::vector<char> buf(64 * 1024);
    for (qint64 total = 0;;) {
        if (cancel) return Result::fail(tx("Abgebrochen."));
        if (!WinHttpReadData(req.h, buf.data(), DWORD(buf.size()), &n)) return Result::fail(tx("Die Verbindung wurde unterbrochen."));
        if (!n) return Result::success();
        if ((total += n) > limit) return Result::fail(tx("Die Update-Datei ist größer als angegeben."));
        if (!sink(buf.data(), n)) return Result::fail(tx("Die Update-Datei lässt sich nicht speichern. Ist genug Platz frei?"));
    }
}
ValueResult<QByteArray> fetchSmall(const QString& url, const std::atomic_bool& cancel) {
    QByteArray b;
    const auto r = fetch(url, 64 * 1024, cancel, [&](const char* d, qint64 n) { b.append(d, n); return true; });
    if (!r) return r;
    return b;
}
} // namespace

QString Updater::defaultUrl() {
    const QString repo = QStringLiteral(TITAN_UPDATE_REPO);
    static const QRegularExpression ok("^[A-Za-z0-9-]+/[A-Za-z0-9._-]+$");
    return ok.match(repo).hasMatch() ? "https://github.com/" + repo + "/releases" : QString();
}
QByteArray Updater::defaultKey() { return QByteArray::fromBase64(kPublicKey); }

Updater::Updater(const QString& base, const QByteArray& key, const QString& current, const QString& dir, QObject* parent)
    : QObject(parent), m_base(base), m_current(current), m_dir(dir), m_key(key) {
    m_timer.setInterval(6 * 3600 * 1000);
    connect(&m_timer, &QTimer::timeout, this, &Updater::check);
}

void Updater::set(State s, const QString& message) { m_state = s; m_message = message; emit changed(); }

void Updater::setAutomatic(bool on) {
    if (!on || !configured()) { m_timer.stop(); return; }
    // Setups frueherer Updates werden nicht mehr gebraucht.
    QDir d(m_dir);
    for (const auto& f : d.entryList({"TitanBoost-*-Setup.exe"}, QDir::Files)) d.remove(f);
    m_timer.start();
    QTimer::singleShot(4000, this, [this] { if (m_timer.isActive()) check(); });
}

void Updater::check() {
    if (!configured() || m_state == Checking || m_state == Downloading || m_state == Installing) return;
    set(Checking);
    runAsync(this, [base = m_base, key = m_key, cur = m_current, c = m_cancel]() -> ValueResult<std::optional<UpdateInfo>> {
        const auto m = fetchSmall(base + "/latest/download/update.json", *c);
        if (!m) return m.result;
        const auto s = fetchSmall(base + "/latest/download/update.json.sig", *c);
        if (!s) return s.result;
        return parse(m.value, QByteArray::fromBase64(s.value.trimmed()), key, cur);
    }, [this](const ValueResult<std::optional<UpdateInfo>>& r) {
        if (!r) { Log::warn("update", r.result.message); m_info.reset(); set(Failed, r.result.message); return; }
        m_info = r.value;
        if (!m_info) { set(UpToDate); return; }
        set(Available);
        if (m_announced != m_info->version) {
            m_announced = m_info->version;
            Log::info("update", "Version " + m_announced + " verfügbar");
            emit found(m_announced);
        }
    });
}

ValueResult<std::optional<UpdateInfo>> Updater::parse(const QByteArray& manifest, const QByteArray& sig, const QByteArray& pub, const QString& current) {
    if (!signature::verify(manifest, sig, pub)) return Result::fail(tx("Das Update ist nicht gültig signiert und wird nicht installiert."), Result::Code::NotAllowed);
    const auto o = QJsonDocument::fromJson(manifest).object();
    UpdateInfo i;
    i.version = o["version"].toString();
    i.notes = o[english() && o.contains("notesEn") ? "notesEn" : "notes"].toString();
    i.sha256 = QByteArray::fromHex(o["sha256"].toString().toLatin1());
    i.size = o["size"].toInteger();
    static const QRegularExpression ok("\\A\\d+\\.\\d+\\.\\d+\\z");
    if (!ok.match(i.version).hasMatch() || i.sha256.size() != 32 || i.size <= 0 || i.size > 500ll * 1024 * 1024) return Result::fail(tx("Die Update-Angaben sind unvollständig."));
    i.fileName = "TitanBoost-" + i.version + "-Setup.exe";
    if (QVersionNumber::fromString(i.version) <= QVersionNumber::fromString(current)) return std::optional<UpdateInfo>();
    return std::optional<UpdateInfo>(i);
}

ValueResult<QString> Updater::download(const QString& url, const UpdateInfo& info, const QString& dir, const std::atomic_bool& cancel, std::atomic_int& percent) {
    const QString path = dir + "/" + info.fileName;
    if (!QDir().mkpath(dir)) return Result::fail(tx("Der Update-Ordner lässt sich nicht anlegen."));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return Result::fail(tx("Die Update-Datei lässt sich nicht speichern."));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    auto r = fetch(url, info.size, cancel, [&](const char* d, qint64 n) {
        hash.addData(QByteArrayView(d, n));
        const bool ok = f.write(d, n) == n;
        percent = int(f.pos() * 100 / info.size);
        return ok;
    });
    if (r && !f.flush()) r = Result::fail(tx("Die Update-Datei lässt sich nicht speichern. Ist genug Platz frei?"));
    const qint64 size = f.pos();
    f.close();
    if (r && (size != info.size || hash.result() != info.sha256)) r = Result::fail(tx("Die Update-Datei ist beschädigt und wurde verworfen."));
    if (!r) { QFile::remove(path); return r; }
    return path;
}

Result Updater::launch(const QString& setup, const UpdateInfo& info) {
    // Offen mit reiner Lesefreigabe: Zwischen Pruefung und Start kann niemand die Datei austauschen.
    const auto h = win::makeHandle(CreateFileW(win::w(QDir::toNativeSeparators(setup)), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!h) return Result::fail(tx("Das Setup lässt sich nicht öffnen."));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    std::vector<char> buf(1 << 20);
    for (DWORD n = 0; ReadFile(h.get(), buf.data(), DWORD(buf.size()), &n, nullptr) && n;) hash.addData(QByteArrayView(buf.data(), qsizetype(n)));
    if (hash.result() != info.sha256) return Result::fail(tx("Die Update-Datei ist beschädigt und wurde verworfen."));
    std::wstring cmd = L"\"" + QDir::toNativeSeparators(setup).toStdWString() + L"\" /SILENT /NORESTART /UPDATE=1";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(win::w(QDir::toNativeSeparators(setup)), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return Result::fail(tx("Das Setup lässt sich nicht starten: ") + win::errorText(GetLastError()));
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return Result::success();
}

void Updater::install() {
    if (!m_info || m_state != Available) return;
    m_percent = 0;
    set(Downloading);
    auto pct = std::make_shared<std::atomic_int>(0);
    m_progress.disconnect();
    connect(&m_progress, &QTimer::timeout, this, [this, pct] { if (m_percent != *pct) { m_percent = *pct; emit changed(); } });
    m_progress.start(200);
    const QString url = m_base + "/download/v" + m_info->version + "/" + m_info->fileName;
    runAsync(this, [url, info = *m_info, dir = m_dir, c = m_cancel, pct]() -> Result {
        const auto file = download(url, info, dir, *c, *pct);
        return file ? launch(file.value, info) : file.result;
    }, [this](const Result& r) {
        m_progress.stop();
        if (!r) { Log::warn("update", r.message); set(Available, r.message); return; }
        Log::info("update", "Setup für Version " + m_info->version + " gestartet");
        set(Installing);
        emit quitRequested();
    });
}
} // namespace titan
