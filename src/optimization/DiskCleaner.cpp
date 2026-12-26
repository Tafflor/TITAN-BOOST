#include "titan/core/Language.h"
#include "titan/optimization/DiskCleaner.h"
#include "titan/core/Logger.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/optimization/GameLibrary.h"
#include "titan/platform/WinUtil.h"
#include <QDir>
#include <QSet>
#include <QStandardPaths>
#include <shellapi.h>
#include <tlhelp32.h>

namespace titan {
namespace {
QString normal(const QString& p) { return QDir::cleanPath(QDir::fromNativeSeparators(p)); }
QString extended(const QString& p) { return "\\\\?\\" + QDir::toNativeSeparators(normal(p)); }
quint64 u64(const FILETIME& f) { return (quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
quint64 cutoff(int hours) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return u64(ft) - quint64(hours) * 3600ull * 10000000ull;
}

QSet<QString> runningNames() {
    QSet<QString> s;
    const auto snap = win::makeHandle(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W e{sizeof e};
    if (snap) for (BOOL ok = Process32FirstW(snap.get(), &e); ok; ok = Process32NextW(snap.get(), &e)) s << QString::fromWCharArray(e.szExeFile).toLower();
    return s;
}
bool isBlocked(const CleanCategory& c, const QSet<QString>& running) {
    for (const auto& b : c.blockedBy) if (running.contains(b)) return true;
    return false;
}

/// Folgt nie Verknuepfungen oder Junctions.
void walk(const QString& dir, quint64 before, CleanCategory& c, const std::atomic_bool& cancel, int depth = 0) {
    if (depth > 40) return;
    WIN32_FIND_DATAW fd;
    const QString pattern = extended(dir) + "\\*";
    const HANDLE h = FindFirstFileExW(win::w(pattern), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_ACCESS_DENIED) c.note = tx("Teile des Ordners sind nur mit Administratorrechten lesbar.");
        return;
    }
    do {
        if (cancel) break;
        const QString name = QString::fromWCharArray(fd.cFileName);
        if (name == "." || name == ".." || (fd.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM))) continue;
        const QString path = dir + "/" + name;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { walk(path, before, c, cancel, depth + 1); continue; }
        if (std::max(u64(fd.ftLastWriteTime), u64(fd.ftCreationTime)) > before) continue;
        const quint64 size = (quint64(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        c.files.push_back({path, size});
        c.bytes += size;
        ++c.fileCount;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

QString finalPath(HANDLE h) {
    wchar_t buf[4096];
    const DWORD n = GetFinalPathNameByHandleW(h, buf, DWORD(std::size(buf)), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!n || n >= std::size(buf)) return {};
    QString s = QString::fromWCharArray(buf, int(n));
    if (s.startsWith("\\\\?\\")) s.remove(0, 4);
    return normal(s).toLower();
}

/// Prueft und loescht ueber dasselbe Handle. So kann der Pfad zwischen Pruefung und Loeschen
/// nicht auf ein anderes Ziel umgebogen werden.
bool deleteFile(const QString& path, const QString& rootFinal, quint64 before) {
    const auto h = win::makeHandle(CreateFileW(win::w(extended(path)), DELETE | FILE_READ_ATTRIBUTES, 0, nullptr,
                                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!h) return false;   // In Benutzung oder ohne Berechtigung
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(h.get(), &info)) return false;
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_SYSTEM)) return false;
    if (u64(info.ftLastWriteTime) > before) return false;
    if (!finalPath(h.get()).startsWith(rootFinal + "/")) return false;
    FILE_DISPOSITION_INFO d{TRUE};
    return SetFileInformationByHandle(h.get(), FileDispositionInfo, &d, sizeof d);
}
} // namespace

bool DiskCleaner::isSafeRoot(const QString& path) {
    const QString p = normal(path).toLower();
    if (p.count('/') < 2 || !QDir::isAbsolutePath(p) || p.startsWith("//")) return false;
    using S = QStandardPaths;
    for (auto loc : {S::DesktopLocation, S::DocumentsLocation, S::DownloadLocation, S::PicturesLocation, S::MusicLocation, S::MoviesLocation, S::HomeLocation}) {
        const QString u = normal(S::writableLocation(loc)).toLower();
        if (u.isEmpty()) continue;
        if (p == u || u.startsWith(p + "/")) return false;
        if (loc != S::HomeLocation && p.startsWith(u + "/")) return false;
    }
    static const QSet<QString> leaf{"temp", "tmp", "cache", "cache_data", "code cache", "gpucache", "cache2", "crashdumps", "reportarchive", "reportqueue",
                                   "shadercache", "dxcache", "dxccache", "glcache", "vkcache", "d3dscache"};
    if (!leaf.contains(p.section('/', -1))) return false;
    const QString win = win::windowsDir().toLower();
    return !p.startsWith(win + "/") || p == win + "/temp";
}

QList<CleanCategory> DiskCleaner::splitByDrive(const QList<CleanCategory>& cats) {
    QList<CleanCategory> out;
    for (const auto& c : cats) {
        QMap<QString, QStringList> byDrive;
        for (const auto& r : c.roots) {
            const QString p = normal(r);
            if (!byDrive[p.left(2).toUpper()].contains(p, Qt::CaseInsensitive)) byDrive[p.left(2).toUpper()] << p;
        }
        for (auto it = byDrive.cbegin(); it != byDrive.cend(); ++it) {
            CleanCategory part = c;
            part.drive = it.key();
            part.roots = it.value();
            out << part;
        }
    }
    return out;
}

QList<CleanCategory> DiskCleaner::defaultCategories() {
    const QString local = win::expandEnv("%LOCALAPPDATA%"), roaming = win::expandEnv("%APPDATA%");
    QList<CleanCategory> c;
    c << CleanCategory{"usertemp", tx("Benutzer-Temp-Ordner"), tx("Temporäre Dateien deiner Programme, älter als 24 Stunden"), {QDir::tempPath()}};
    c << CleanCategory{"wintemp", tx("Windows-Temp-Ordner"), tx("Temporäre Dateien von Windows und Installationen, älter als 24 Stunden"), {win::windowsDir() + "/Temp"}};
    c << CleanCategory{"crash", tx("Absturzberichte"), tx("Speicherabbilder und Fehlerberichte abgestürzter Programme, älter als 7 Tage"),
                       {local + "/CrashDumps", local + "/Microsoft/Windows/WER/ReportArchive", local + "/Microsoft/Windows/WER/ReportQueue"}, 24 * 7};
    const auto chromium = [&](const QString& id, const QString& name, const QString& base, const QString& exe) {
        CleanCategory b{id, name + tx("-Cache"), tx("Zwischengespeicherte Webinhalte. Passwörter, Verlauf und Cookies bleiben erhalten"), {}, 0, false};
        b.blockedBy = {exe};
        for (const auto& prof : QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (prof == "Default" || prof.startsWith("Profile "))
                for (const char* sub : {"Cache/Cache_Data", "Code Cache", "GPUCache"})
                    if (QDir(base + "/" + prof + "/" + sub).exists()) b.roots << base + "/" + prof + "/" + sub;
        if (!b.roots.isEmpty()) c << b;
    };
    chromium("chrome", "Google Chrome", local + "/Google/Chrome/User Data", "chrome.exe");
    chromium("edge", "Microsoft Edge", local + "/Microsoft/Edge/User Data", "msedge.exe");
    chromium("brave", "Brave", local + "/BraveSoftware/Brave-Browser/User Data", "brave.exe");
    CleanCategory ff{"firefox", tx("Mozilla Firefox-Cache"), tx("Zwischengespeicherte Webinhalte. Passwörter, Verlauf und Cookies bleiben erhalten"), {}, 0, false};
    ff.blockedBy = {"firefox.exe"};
    for (const auto& prof : QDir(local + "/Mozilla/Firefox/Profiles").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (QDir(prof.filePath() + "/cache2").exists()) ff.roots << prof.filePath() + "/cache2";
    if (!ff.roots.isEmpty()) c << ff;
    for (const auto& [id, name, dir, exe] : {std::tuple{"discord", "Discord", "discord", "discord.exe"}, std::tuple{"slack", "Slack", "Slack", "slack.exe"}}) {
        CleanCategory a{id, QString(name) + tx("-Cache"), tx("Zwischengespeicherte Medien und Skripte der App"), {}, 0, false};
        a.blockedBy = {exe};
        for (const char* sub : {"Cache/Cache_Data", "Code Cache", "GPUCache"})
            if (QDir(roaming + "/" + dir + "/" + sub).exists()) a.roots << roaming + "/" + dir + "/" + sub;
        if (!a.roots.isEmpty()) c << a;
    }
    const QString rebuild = tx("Spiele bauen ihn neu auf. Direkt danach können sie länger laden oder kurz ruckeln");
    CleanCategory shader{"shader", tx("Shader-Cache der Grafikkarte"), rebuild, {}, 24, false};
    for (const QString& p : {local + "/NVIDIA/DXCache", local + "/NVIDIA/GLCache", local + "Low/NVIDIA/PerDriverVersion/DXCache",
                             local + "/AMD/DxCache", local + "/AMD/DxcCache", local + "/AMD/VkCache", local + "/D3DSCache"})
        if (QDir(p).exists()) shader.roots << p;
    if (!shader.roots.isEmpty()) c << shader;
    CleanCategory steam{"steamshader", tx("Steam-Shader-Cache"), rebuild, {}, 24, false};
    steam.blockedBy = {"steam.exe"};
    for (const auto& lib : GameLibrary::steamLibraries())
        if (QDir(lib + "/steamapps/shadercache").exists()) steam.roots << lib + "/steamapps/shadercache";
    if (!steam.roots.isEmpty()) c << steam;

    c = splitByDrive(c);
    for (const auto& v : readVolumes()) {
        if (v.root.size() != 3) continue;   // nur Laufwerksbuchstaben
        CleanCategory bin{"recycle", tx("Papierkorb"), tx("Bereits gelöschte Dateien dieses Laufwerks. Danach sind sie nicht wiederherstellbar"), {}, 0, false, true};
        bin.drive = v.root.left(2).toUpper();
        c << bin;
    }
    return c;
}

QList<CleanCategory> DiskCleaner::scan(QList<CleanCategory> cats, const std::atomic_bool& cancel) {
    const auto running = runningNames();
    for (auto& c : cats) {
        if (cancel) break;
        c.files.clear();
        c.bytes = c.fileCount = 0;
        c.note.clear();
        if (c.recycleBin) {
            SHQUERYRBINFO i{sizeof i};
            if (!c.drive.isEmpty() && SUCCEEDED(SHQueryRecycleBinW(win::w(c.drive + "\\"), &i))) { c.bytes = quint64(i.i64Size); c.fileCount = quint64(i.i64NumItems); }
            continue;
        }
        for (const auto& r : c.roots) {
            if (!isSafeRoot(r)) { c.note = tx("Ungewöhnlicher Ordner, wird aus Sicherheitsgründen ausgelassen."); continue; }
            walk(normal(r), cutoff(c.minAgeHours), c, cancel);
        }
        c.blocked = isBlocked(c, running);
        if (c.blocked) c.note = tx("Bitte zuerst das Programm schließen, dann neu analysieren.");
    }
    return cats;
}

CleanResult DiskCleaner::clean(const QList<CleanCategory>& cats, const std::atomic_bool& cancel, const std::function<void(int)>& progress) {
    CleanResult res;
    const auto running = runningNames();
    quint64 total = 0, done = 0;
    int last = -1;
    for (const auto& c : cats) total += c.files.size();
    for (const auto& c : cats) {
        if (cancel) break;
        if (c.recycleBin) {
            if (!c.fileCount || c.drive.isEmpty()) continue;   // ohne Laufwerk wuerde Windows alle Papierkoerbe leeren
            if (SUCCEEDED(SHEmptyRecycleBinW(nullptr, win::w(c.drive + "\\"), SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND))) {
                res.bytes += c.bytes;
                res.files += c.fileCount;
            } else res.skipped += c.fileCount;
            continue;
        }
        if (isBlocked(c, running)) { res.skipped += c.files.size(); done += c.files.size(); continue; }
        for (const auto& root : c.roots) {
            if (!isSafeRoot(root)) continue;
            const auto rh = win::makeHandle(CreateFileW(win::w(extended(root)), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                                        nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            BY_HANDLE_FILE_INFORMATION ri;
            if (!rh || !GetFileInformationByHandle(rh.get(), &ri) || (ri.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            const QString rootFinal = finalPath(rh.get()), prefix = normal(root) + "/";
            if (rootFinal.isEmpty()) continue;
            for (const auto& f : c.files) {
                if (cancel) break;
                if (!f.path.startsWith(prefix)) continue;
                if (deleteFile(f.path, rootFinal, cutoff(c.minAgeHours))) { res.bytes += f.size; ++res.files; }
                else ++res.skipped;
                if (const int pct = int(++done * 100 / std::max<quint64>(total, 1)); pct != last && progress) progress(last = pct);
            }
        }
    }
    Log::info("cleaner", QString("%1 Dateien gelöscht, %2 übersprungen, %3 Bytes frei").arg(res.files).arg(res.skipped).arg(res.bytes));
    return res;
}
} // namespace titan
