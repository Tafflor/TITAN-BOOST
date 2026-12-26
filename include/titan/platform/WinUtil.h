#pragma once
#include <windows.h>
#include <objbase.h>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>

namespace titan::win {

struct HandleDeleter {
    using pointer = HANDLE;
    void operator()(HANDLE h) const { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};
/// INVALID_HANDLE_VALUE wird auf nullptr abgebildet, damit die bool-Pruefung stimmt.
using UniqueHandle = std::unique_ptr<void, HandleDeleter>;
inline UniqueHandle makeHandle(HANDLE h) { return UniqueHandle(h == INVALID_HANDLE_VALUE ? nullptr : h); }

class ComScope {
public:
    explicit ComScope(DWORD model = COINIT_MULTITHREADED) : m_hr(CoInitializeEx(nullptr, model)) {}
    ~ComScope() { if (SUCCEEDED(m_hr)) CoUninitialize(); }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
private:
    HRESULT m_hr;
};

inline const wchar_t* w(const QString& s) { return reinterpret_cast<const wchar_t*>(s.utf16()); }

QString errorText(DWORD code);
bool isElevated();
/// Startet das Programm mit UAC-Abfrage neu. false, wenn der Benutzer ablehnt.
bool relaunchElevated();
QString expandEnv(const QString& s);
std::optional<QString> regString(HKEY root, const QString& path, const QString& name, REGSAM view = 0);
std::optional<quint32> regDword(HKEY root, const QString& path, const QString& name, REGSAM view = 0);
QStringList regSubKeys(HKEY root, const QString& path, REGSAM view = 0);
struct FileInfo { QString company, description; };
FileInfo fileInfo(const QString& path);
/// Zieht den Programmpfad aus einer Befehlszeile, auch ohne Anfuehrungszeichen.
QString exeFromCommand(const QString& commandLine);
QString windowsDir();

} // namespace titan::win
