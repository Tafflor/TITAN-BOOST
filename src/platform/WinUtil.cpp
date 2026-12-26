#include "titan/core/Language.h"
#include "titan/platform/WinUtil.h"
#include <QDir>
#include <QFileInfo>
#include <shellapi.h>
#include <shlwapi.h>
#include <vector>

namespace titan::win {

QString errorText(DWORD code) {
    wchar_t* buf = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<wchar_t*>(&buf), 0, nullptr);
    QString s = n ? QString::fromWCharArray(buf, int(n)).trimmed() : QString(tx("Fehler 0x%1")).arg(code, 8, 16, QChar('0'));
    if (buf) LocalFree(buf);
    return s;
}

bool isElevated() {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) return false;
    UniqueHandle token(raw);
    TOKEN_ELEVATION e{};
    DWORD size = 0;
    return GetTokenInformation(raw, TokenElevation, &e, sizeof e, &size) && e.TokenIsElevated;
}

bool relaunchElevated() {
    wchar_t path[MAX_PATH * 4];
    GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
    const std::wstring args = L"--wait-pid " + std::to_wstring(GetCurrentProcessId());
    SHELLEXECUTEINFOW info{sizeof info};
    info.lpVerb = L"runas";
    info.lpFile = path;
    info.lpParameters = args.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}

QString expandEnv(const QString& s) {
    const DWORD n = ExpandEnvironmentStringsW(w(s), nullptr, 0);
    if (!n) return s;
    std::vector<wchar_t> buf(n);
    ExpandEnvironmentStringsW(w(s), buf.data(), n);
    return QString::fromWCharArray(buf.data());
}

std::optional<QString> regString(HKEY root, const QString& path, const QString& name, REGSAM view) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, w(path), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return std::nullopt;
    DWORD type = 0, size = 0;
    std::optional<QString> out;
    if (RegQueryValueExW(key, w(name), nullptr, &type, nullptr, &size) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        std::vector<wchar_t> buf(size / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(key, w(name), nullptr, nullptr, reinterpret_cast<BYTE*>(buf.data()), &size) == ERROR_SUCCESS)
            out = QString::fromWCharArray(buf.data());
    }
    RegCloseKey(key);
    return out;
}

std::optional<quint32> regDword(HKEY root, const QString& path, const QString& name, REGSAM view) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, w(path), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return std::nullopt;
    DWORD v = 0, type = 0, size = sizeof v;
    const auto rc = RegQueryValueExW(key, w(name), nullptr, &type, reinterpret_cast<BYTE*>(&v), &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || type != REG_DWORD) return std::nullopt;
    return v;
}

QStringList regSubKeys(HKEY root, const QString& path, REGSAM view) {
    QStringList out;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, w(path), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return out;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD n = DWORD(std::size(name));
        if (RegEnumKeyExW(key, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        out << QString::fromWCharArray(name, int(n));
    }
    RegCloseKey(key);
    return out;
}

FileInfo fileInfo(const QString& path) {
    FileInfo out;
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(w(path), &dummy);
    if (!size) return out;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(w(path), 0, size, data.data())) return out;
    struct Lang { WORD lang, cp; }* langs = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&langs), &len) || len < sizeof(Lang)) return out;
    const auto value = [&](const char* key) {
        const QString q = QString("\\StringFileInfo\\%1%2\\%3").arg(langs[0].lang, 4, 16, QChar('0')).arg(langs[0].cp, 4, 16, QChar('0')).arg(key);
        wchar_t* text = nullptr;
        UINT n = 0;
        return VerQueryValueW(data.data(), w(q), reinterpret_cast<void**>(&text), &n) && n ? QString::fromWCharArray(text).trimmed() : QString();
    };
    out.company = value("CompanyName");
    out.description = value("FileDescription");
    return out;
}

QString exeFromCommand(const QString& commandLine) {
    const QString s = expandEnv(commandLine).trimmed();
    if (s.startsWith('"')) return s.mid(1, s.indexOf('"', 1) - 1);
    if (QFileInfo(s).isFile()) return s;
    // Unquotierte Pfade mit Leerzeichen: schrittweise verlaengern, bis eine Datei existiert.
    for (int i = int(s.indexOf(' ')); i > 0; i = int(s.indexOf(' ', i + 1))) {
        const QString part = s.left(i);
        if (QFileInfo(part).isFile()) return part;
        if (QFileInfo(part + ".exe").isFile()) return part + ".exe";
    }
    const QString first = s.section(' ', 0, 0);
    wchar_t found[MAX_PATH];
    if (!first.contains('\\') && SearchPathW(nullptr, w(first), L".exe", MAX_PATH, found, nullptr))
        return QString::fromWCharArray(found);
    const int exe = int(s.indexOf(".exe", 0, Qt::CaseInsensitive));
    return exe > 0 ? s.left(exe + 4) : first;
}

QString windowsDir() {
    wchar_t buf[MAX_PATH];
    GetSystemWindowsDirectoryW(buf, MAX_PATH);
    return QDir::fromNativeSeparators(QString::fromWCharArray(buf));
}
} // namespace titan::win
