#include "titan/core/Language.h"
#include "titan/optimization/StartupManager.h"
#include "titan/platform/ChangeHandlers.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QDir>
#include <QFileInfo>
#include <comdef.h>
#include <shlobj.h>
#include <taskschd.h>
#include <vector>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace titan {
namespace {
const QString kApproved = "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\";

bool readEnabled(const QString& target) {
    RegistryValueHandler h;
    const auto v = h.read(target);
    if (!v || v.value["absent"].toBool()) return true;
    return StartupManager::approvedMeansEnabled(QByteArray::fromBase64(v.value["data"].toString().toLatin1()));
}

void markProtected(StartupItem& it) {
    const QString reason = win::protectionReason(QFileInfo(QDir::fromNativeSeparators(it.path)).fileName(), it.path, win::windowsDir());
    if (reason == "Sicherheitssoftware" || reason == "Anti-Cheat") it.protectReason = reason;
}

void finish(StartupItem& it) {
    if (it.path.isEmpty()) it.path = win::exeFromCommand(it.command);
    it.publisher = win::fileInfo(it.path).company;
    markProtected(it);
}

void addRunKey(QList<StartupItem>& out, HKEY root, const QString& rootName, const QString& path, REGSAM view, const QString& approved) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, win::w(path), 0, KEY_READ | view, &key) != ERROR_SUCCESS) return;
    for (DWORD i = 0;; ++i) {
        wchar_t name[1024];
        std::vector<wchar_t> data(16384);
        DWORD n = DWORD(std::size(name)), size = DWORD((data.size() - 1) * sizeof(wchar_t)), type = 0;
        const LONG rc = RegEnumValueW(key, i, name, &n, nullptr, &type, reinterpret_cast<BYTE*>(data.data()), &size);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || n == 0) continue;
        StartupItem it;
        it.name = QString::fromWCharArray(name, int(n));
        it.command = QString::fromWCharArray(data.data());
        it.location = rootName + "\\" + path;
        it.needsAdmin = root == HKEY_LOCAL_MACHINE;
        it.changeKind = "registry";
        it.changeTarget = RegistryValueHandler::makeTarget(rootName, kApproved + approved, it.name);
        it.enabled = readEnabled(it.changeTarget);
        finish(it);
        out << it;
    }
    RegCloseKey(key);
}

void addFolder(QList<StartupItem>& out, const KNOWNFOLDERID& id, const QString& rootName) {
    wchar_t* raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) return;
    const QString dir = QString::fromWCharArray(raw);
    CoTaskMemFree(raw);
    for (const auto& f : QDir(dir).entryInfoList(QDir::Files | QDir::Hidden)) {
        if (f.fileName().compare("desktop.ini", Qt::CaseInsensitive) == 0) continue;
        StartupItem it;
        it.source = StartupItem::StartupFolder;
        it.name = f.completeBaseName();
        it.command = QDir::toNativeSeparators(f.absoluteFilePath());
        const QString target = f.symLinkTarget();
        it.path = QDir::toNativeSeparators(target.isEmpty() ? f.absoluteFilePath() : target);
        it.location = QDir::toNativeSeparators(dir);
        it.needsAdmin = rootName == "HKLM";
        it.changeKind = "registry";
        it.changeTarget = RegistryValueHandler::makeTarget(rootName, kApproved + "StartupFolder", f.fileName());
        it.enabled = readEnabled(it.changeTarget);
        finish(it);
        out << it;
    }
}

QString take(BSTR b) {
    const QString s = b ? QString::fromWCharArray(b) : QString();
    SysFreeString(b);
    return s;
}

void addTasks(QList<StartupItem>& out, ITaskFolder* folder) {
    ComPtr<IRegisteredTaskCollection> tasks;
    LONG n = 0;
    if (SUCCEEDED(folder->GetTasks(TASK_ENUM_HIDDEN, &tasks))) tasks->get_Count(&n);
    for (LONG i = 1; i <= n; ++i) {
        ComPtr<IRegisteredTask> task;
        ComPtr<ITaskDefinition> def;
        ComPtr<ITriggerCollection> triggers;
        if (FAILED(tasks->get_Item(_variant_t(i), &task)) || FAILED(task->get_Definition(&def)) || FAILED(def->get_Triggers(&triggers))) continue;
        LONG tc = 0;
        bool atStart = false;
        triggers->get_Count(&tc);
        for (LONG t = 1; t <= tc; ++t) {
            ComPtr<ITrigger> tr;
            TASK_TRIGGER_TYPE2 type{};
            if (SUCCEEDED(triggers->get_Item(t, &tr)) && SUCCEEDED(tr->get_Type(&type)))
                atStart |= type == TASK_TRIGGER_LOGON || type == TASK_TRIGGER_BOOT;
        }
        if (!atStart) continue;
        StartupItem it;
        it.source = StartupItem::ScheduledTask;
        BSTR b = nullptr;
        if (SUCCEEDED(task->get_Name(&b))) it.name = take(b);
        b = nullptr;
        if (SUCCEEDED(task->get_Path(&b))) it.changeTarget = take(b);
        VARIANT_BOOL on = VARIANT_TRUE;
        task->get_Enabled(&on);
        it.enabled = on != VARIANT_FALSE;
        ComPtr<IActionCollection> actions;
        ComPtr<IAction> action;
        ComPtr<IExecAction> exec;
        if (SUCCEEDED(def->get_Actions(&actions)) && SUCCEEDED(actions->get_Item(1, &action)) && SUCCEEDED(action.As(&exec))) {
            b = nullptr;
            if (SUCCEEDED(exec->get_Path(&b))) it.path = win::expandEnv(take(b).remove('"'));
            b = nullptr;
            exec->get_Arguments(&b);
            it.command = (it.path + " " + take(b)).trimmed();
        }
        ComPtr<IPrincipal> principal;
        TASK_RUNLEVEL_TYPE level = TASK_RUNLEVEL_LUA;
        if (SUCCEEDED(def->get_Principal(&principal))) principal->get_RunLevel(&level);
        it.needsAdmin = level == TASK_RUNLEVEL_HIGHEST;
        it.location = tx("Aufgabenplanung ") + it.changeTarget;
        it.changeKind = "task";
        if (!it.path.isEmpty()) it.publisher = win::fileInfo(it.path).company;
        markProtected(it);
        out << it;
    }
    ComPtr<ITaskFolderCollection> subs;
    LONG sc = 0;
    if (SUCCEEDED(folder->GetFolders(0, &subs))) subs->get_Count(&sc);
    for (LONG i = 1; i <= sc; ++i) {
        ComPtr<ITaskFolder> sub;
        if (FAILED(subs->get_Item(_variant_t(i), &sub))) continue;
        BSTR b = nullptr;
        sub->get_Path(&b);
        // Aufgaben unter \Microsoft gehoeren zu Windows und bleiben unangetastet.
        if (take(b).compare("\\Microsoft", Qt::CaseInsensitive) != 0) addTasks(out, sub.Get());
    }
}
} // namespace

bool StartupManager::approvedMeansEnabled(const QByteArray& d) { return d.isEmpty() || (quint8(d[0]) & 1) == 0; }

QJsonObject StartupManager::stateValue(const StartupItem& item, bool on) {
    if (item.changeKind == "task") return TaskEnabledHandler::enabled(on);
    QByteArray d(12, '\0');
    d[0] = char(on ? 2 : 3);
    if (!on) {
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        memcpy(d.data() + 4, &ft, sizeof ft);
    }
    return RegistryValueHandler::binary(d);
}

QList<StartupItem> StartupManager::items() const {
    win::ComScope com(COINIT_APARTMENTTHREADED);   // Qt loest .lnk-Dateien im selben Modell auf
    QList<StartupItem> out;
    const QString run = "Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    addRunKey(out, HKEY_CURRENT_USER, "HKCU", run, KEY_WOW64_64KEY, "Run");
    addRunKey(out, HKEY_LOCAL_MACHINE, "HKLM", run, KEY_WOW64_64KEY, "Run");
    addRunKey(out, HKEY_LOCAL_MACHINE, "HKLM", "Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run", KEY_WOW64_64KEY, "Run32");
    addFolder(out, FOLDERID_Startup, "HKCU");
    addFolder(out, FOLDERID_CommonStartup, "HKLM");
    ComPtr<ITaskService> svc;
    ComPtr<ITaskFolder> root;
    if (SUCCEEDED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&svc)))
        && SUCCEEDED(svc->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t())) && SUCCEEDED(svc->GetFolder(_bstr_t(L"\\"), &root)))
        addTasks(out, root.Get());
    return out;
}

Result StartupManager::setEnabled(const StartupItem& item, bool on, const QString& session) {
    if (!on && !item.protectReason.isEmpty())
        return Result::fail(tx(item.protectReason) + tx(" wird nicht deaktiviert."), Result::Code::NotAllowed);
    // Haben wir den Eintrag selbst umgeschaltet, ist Zurueckschalten eine echte Wiederherstellung.
    for (const auto& r : m_backup.active()) {
        if (r.kind != item.changeKind || r.target != item.changeTarget) continue;
        const bool wasOn = r.kind == "task" ? r.oldValue["enabled"].toBool()
            : r.oldValue["absent"].toBool() || approvedMeansEnabled(QByteArray::fromBase64(r.oldValue["data"].toString().toLatin1()));
        if (wasOn == on) return m_backup.revert(r.id);
        break;
    }
    return m_backup.apply({session, tx("Autostart"), item.changeKind, item.changeTarget,
                           QString(tx("Autostart „%1“ %2")).arg(item.name, on ? tx("aktiviert") : tx("deaktiviert")), stateValue(item, on), false}).result;
}
} // namespace titan
