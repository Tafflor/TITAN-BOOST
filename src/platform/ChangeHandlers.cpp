#include "titan/core/Language.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/PowerManager.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QUuid>
#include <comdef.h>
#include <taskschd.h>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace titan {
namespace {
Result fromWin32(DWORD rc) {
    if (rc == ERROR_SUCCESS) return Result::success();
    return Result::fail(win::errorText(rc), rc == ERROR_ACCESS_DENIED ? Result::Code::AccessDenied : Result::Code::Failed);
}
struct RegTarget { HKEY root; QString path, name; };
std::optional<RegTarget> parse(const QString& t) {
    const auto p = t.split('|');
    if (p.size() != 3) return std::nullopt;
    if (p[0] != "HKCU" && p[0] != "HKLM") return std::nullopt;
    return RegTarget{p[0] == "HKCU" ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE, p[1], p[2]};
}
} // namespace

// ---- Registry -------------------------------------------------------------
QString RegistryValueHandler::makeTarget(const QString& r, const QString& p, const QString& n) { return r + "|" + p + "|" + n; }
QJsonObject RegistryValueHandler::binary(const QByteArray& d) { return {{"type", int(REG_BINARY)}, {"data", QString::fromLatin1(d.toBase64())}}; }
QJsonObject RegistryValueHandler::dword(quint32 v) {
    return {{"type", int(REG_DWORD)}, {"data", QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(&v), sizeof v).toBase64())}};
}
QJsonObject RegistryValueHandler::string(const QString& s) {
    return {{"type", int(REG_SZ)}, {"data", QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(s.utf16()), (s.size() + 1) * 2).toBase64())}};
}
QJsonObject RegistryValueHandler::absent() { return {{"absent", true}}; }

bool RegistryValueHandler::isAllowed(const QString& target) {
    const auto p = target.split('|');
    if (p.size() != 3 || p[2].isEmpty()) return false;
    const QString path = p[1].toLower(), name = p[2].toLower();
    static const QString approved = "software\\microsoft\\windows\\currentversion\\explorer\\startupapproved\\";
    if ((p[0] == "HKCU" || p[0] == "HKLM")
        && (path == approved + "run" || path == approved + "run32" || path == approved + "startupfolder")) return true;
    if (p[0] != "HKCU") return false;
    if (path == "software\\microsoft\\gamebar" && name == "autogamemodeenabled") return true;
    return path == "software\\microsoft\\windows\\currentversion\\run" && name == "titanboost";   // nur der eigene Eintrag
}

ValueResult<QJsonObject> RegistryValueHandler::read(const QString& target) {
    const auto t = parse(target);
    if (!t || !isAllowed(target)) return Result::fail(tx("Dieser Registry-Wert ist nicht freigegeben."), Result::Code::NotAllowed);
    HKEY key = nullptr;
    LONG rc = RegOpenKeyExW(t->root, win::w(t->path), 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    if (rc == ERROR_FILE_NOT_FOUND) return absent();
    if (rc != ERROR_SUCCESS) return fromWin32(DWORD(rc));
    DWORD type = 0, size = 0;
    rc = RegQueryValueExW(key, win::w(t->name), nullptr, &type, nullptr, &size);
    QByteArray data(int(size), '\0');
    if (rc == ERROR_SUCCESS) rc = RegQueryValueExW(key, win::w(t->name), nullptr, &type, reinterpret_cast<BYTE*>(data.data()), &size);
    RegCloseKey(key);
    if (rc == ERROR_FILE_NOT_FOUND) return absent();
    if (rc != ERROR_SUCCESS) return fromWin32(DWORD(rc));
    return QJsonObject{{"type", int(type)}, {"data", QString::fromLatin1(data.toBase64())}};
}

Result RegistryValueHandler::write(const QString& target, const QJsonObject& v) {
    const auto t = parse(target);
    if (!t || !isAllowed(target)) return Result::fail(tx("Dieser Registry-Wert ist nicht freigegeben."), Result::Code::NotAllowed);
    HKEY key = nullptr;
    const bool remove = v["absent"].toBool();
    LONG rc = remove ? RegOpenKeyExW(t->root, win::w(t->path), 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &key)
                     : RegCreateKeyExW(t->root, win::w(t->path), 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr);
    if (remove && rc == ERROR_FILE_NOT_FOUND) return Result::success();
    if (rc != ERROR_SUCCESS) return fromWin32(DWORD(rc));
    if (remove) {
        rc = RegDeleteValueW(key, win::w(t->name));
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    } else {
        const QByteArray d = QByteArray::fromBase64(v["data"].toString().toLatin1());
        rc = RegSetValueExW(key, win::w(t->name), 0, DWORD(v["type"].toInt()), reinterpret_cast<const BYTE*>(d.constData()), DWORD(d.size()));
    }
    RegCloseKey(key);
    return fromWin32(DWORD(rc));
}

// ---- Energieprofil --------------------------------------------------------
ValueResult<QJsonObject> PowerPlanHandler::read(const QString&) {
    const QString g = win::activePowerPlan();
    if (g.isEmpty()) return Result::fail(tx("Das aktive Energieprofil ist nicht lesbar."));
    return plan(g);
}
Result PowerPlanHandler::write(const QString&, const QJsonObject& v) { return win::setActivePowerPlan(v["guid"].toString()); }

// ---- Geplante Aufgaben ----------------------------------------------------
static Result openTask(const QString& path, ComPtr<IRegisteredTask>& task) {
    const auto check = [](HRESULT hr) {
        if (SUCCEEDED(hr)) return Result::success();
        if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
            return Result::fail(tx("Die Aufgabe existiert nicht mehr."), Result::Code::Gone);
        return Result::fail(win::errorText(DWORD(hr)), hr == E_ACCESSDENIED ? Result::Code::AccessDenied : Result::Code::Failed);
    };
    ComPtr<ITaskService> svc;
    if (auto r = check(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&svc))); !r) return r;
    if (auto r = check(svc->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t())); !r) return r;
    ComPtr<ITaskFolder> root;
    if (auto r = check(svc->GetFolder(_bstr_t(L"\\"), &root)); !r) return r;
    return check(root->GetTask(_bstr_t(win::w(path)), &task));
}
ValueResult<QJsonObject> TaskEnabledHandler::read(const QString& path) {
    win::ComScope com;
    ComPtr<IRegisteredTask> task;
    if (auto r = openTask(path, task); !r) return r;
    VARIANT_BOOL on = VARIANT_FALSE;
    if (FAILED(task->get_Enabled(&on))) return Result::fail(tx("Der Status der Aufgabe ist nicht lesbar."));
    return enabled(on != VARIANT_FALSE);
}
Result TaskEnabledHandler::write(const QString& path, const QJsonObject& v) {
    win::ComScope com;
    ComPtr<IRegisteredTask> task;
    if (auto r = openTask(path, task); !r) return r;
    const HRESULT hr = task->put_Enabled(v["enabled"].toBool() ? VARIANT_TRUE : VARIANT_FALSE);
    return SUCCEEDED(hr) ? Result::success()
                         : Result::fail(win::errorText(DWORD(hr)), hr == E_ACCESSDENIED ? Result::Code::AccessDenied : Result::Code::Failed);
}

// ---- Prozessprioritaet ----------------------------------------------------
QString ProcessPriorityHandler::makeTarget(quint32 pid, quint64 created, const QString& name) {
    return QString("%1:%2:%3").arg(pid).arg(created).arg(name);
}
QJsonObject ProcessPriorityHandler::level(Level l) {
    return {{"class", int(l == BelowNormal ? BELOW_NORMAL_PRIORITY_CLASS : ABOVE_NORMAL_PRIORITY_CLASS)}};
}
static Result openProcess(const QString& target, DWORD access, win::UniqueHandle& h) {
    const quint32 pid = target.section(':', 0, 0).toUInt();
    const quint64 created = target.section(':', 1, 1).toULongLong();
    const QString name = target.section(':', 2);
    if (const quint64 now = win::processCreationTime(pid); !now || now != created)
        return Result::fail(tx("Der Prozess läuft nicht mehr."), Result::Code::Gone);
    if (win::isAntiCheat(name) || win::hasOwnAntiCheat(name)) return Result::fail(tx("Anti-Cheat-Prozesse werden nie verändert."), Result::Code::NotAllowed);
    h = win::makeHandle(OpenProcess(access, FALSE, pid));
    return h ? Result::success() : fromWin32(GetLastError());
}
ValueResult<QJsonObject> ProcessPriorityHandler::read(const QString& target) {
    win::UniqueHandle h;
    if (auto r = openProcess(target, PROCESS_QUERY_LIMITED_INFORMATION, h); !r) return r;
    const DWORD c = GetPriorityClass(h.get());
    if (!c) return fromWin32(GetLastError());
    return QJsonObject{{"class", int(c)}};
}
Result ProcessPriorityHandler::write(const QString& target, const QJsonObject& v) {
    win::UniqueHandle h;
    if (auto r = openProcess(target, PROCESS_SET_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, h); !r) return r;
    return SetPriorityClass(h.get(), DWORD(v["class"].toInt())) ? Result::success() : fromWin32(GetLastError());
}

void registerSystemHandlers(BackupManager& b) {
    b.addHandler(std::make_unique<RegistryValueHandler>());
    b.addHandler(std::make_unique<PowerPlanHandler>());
    b.addHandler(std::make_unique<TaskEnabledHandler>());
    b.addHandler(std::make_unique<ProcessPriorityHandler>());
}
} // namespace titan
