#include "titan/core/Language.h"
#include "titan/platform/ProcessService.h"
#include "titan/platform/WinUtil.h"
#include <QDir>
#include <QMutexLocker>
#include <QSet>
#include <intrin.h>
#include <psapi.h>
#include <tlhelp32.h>

namespace titan::win {
namespace {
quint64 u64(const FILETIME& f) { return (quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime; }

const QSet<QString>& systemNames() {
    static const QSet<QString> s{"system", "system idle process", "[system process]", "registry", "memory compression", "secure system",
        "smss.exe", "csrss.exe", "wininit.exe", "winlogon.exe", "services.exe", "lsass.exe", "lsaiso.exe", "svchost.exe",
        "dwm.exe", "explorer.exe", "fontdrvhost.exe", "audiodg.exe", "sihost.exe", "ctfmon.exe", "taskhostw.exe",
        "runtimebroker.exe", "spoolsv.exe", "conhost.exe", "dllhost.exe", "wudfhost.exe", "shellexperiencehost.exe",
        "startmenuexperiencehost.exe", "searchhost.exe", "textinputhost.exe", "applicationframehost.exe"};
    return s;
}
const QSet<QString>& securityNames() {
    static const QSet<QString> s{"msmpeng.exe", "nissrv.exe", "mpdefendercoreservice.exe", "securityhealthservice.exe",
        "securityhealthsystray.exe", "smartscreen.exe", "avgui.exe", "avastui.exe", "avastsvc.exe", "avgsvc.exe", "avp.exe",
        "avpui.exe", "bdagent.exe", "vsserv.exe", "bdservicehost.exe", "ekrn.exe", "egui.exe", "mbam.exe", "mbamservice.exe",
        "nortonsecurity.exe", "mcshield.exe", "sophosui.exe", "savservice.exe", "avgnt.exe", "avguard.exe", "csfalconservice.exe",
        "sentinelagent.exe"};
    return s;
}
BOOL CALLBACK collectWindowPids(HWND h, LPARAM p) {
    if (IsWindowVisible(h) && !GetWindow(h, GW_OWNER) && GetWindowTextLengthW(h) > 0) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        reinterpret_cast<QSet<quint32>*>(p)->insert(pid);
    }
    return TRUE;
}
} // namespace

bool isAntiCheat(const QString& exe) {
    static const QSet<QString> s{"easyanticheat.exe", "easyanticheat_eos.exe", "easyanticheat_setup.exe", "beservice.exe",
        "beservice_x64.exe", "bedaisy.exe", "vgc.exe", "vgtray.exe", "vgm.exe", "faceitservice.exe", "faceit.exe",
        "faceitclient.exe", "esportal.exe", "esea.exe", "pnkbstra.exe", "pnkbstrb.exe", "ricochet.exe", "gameguard.des",
        "gamemon.des", "gamemon64.des", "ace-guard client.exe", "sguard64.exe", "sguardsvc64.exe", "eaanticheat.gameservice.exe",
        "eaanticheat.gameservicelauncher.exe"};
    return s.contains(exe.toLower());
}

bool hasOwnAntiCheat(const QString& exe) { return !exe.compare("RobloxPlayerBeta.exe", Qt::CaseInsensitive); }

QString protectionReason(const QString& exeName, const QString& path, const QString& windowsDirectory) {
    const QString n = exeName.toLower();
    if (isAntiCheat(n)) return "Anti-Cheat";
    if (securityNames().contains(n)) return "Sicherheitssoftware";
    if (systemNames().contains(n)) return "Windows-Systemprozess";
    if (path.isEmpty()) return "Kein Zugriff, vermutlich Systemdienst";
    const QString p = QDir::fromNativeSeparators(path).toLower();
    if (p.startsWith(QDir::fromNativeSeparators(windowsDirectory).toLower() + "/")) return "Windows-Komponente";
    if (p.contains("/windows defender/") || p.contains("/microsoft/windows defender")) return "Sicherheitssoftware";
    return {};
}

quint64 processCreationTime(quint32 pid) {
    const auto h = makeHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    FILETIME c, e, k, u;
    if (!h || !GetProcessTimes(h.get(), &c, &e, &k, &u)) return 0;
    DWORD code = 0;
    if (GetExitCodeProcess(h.get(), &code) && code != STILL_ACTIVE) return 0;
    return u64(c);
}

quint32 foregroundPid() {
    DWORD pid = 0;
    if (const HWND h = GetForegroundWindow()) GetWindowThreadProcessId(h, &pid);
    return pid;
}

QList<ProcessInfo> ProcessSampler::sample() {
    QMutexLocker lock(&m_mutex);
    QList<ProcessInfo> out;
    const auto snap = makeHandle(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap) return out;

    QSet<quint32> windows;
    EnumWindows(collectWindowPids, reinterpret_cast<LPARAM>(&windows));
    const double cpus = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    const QString winDir = windowsDir();
    const DWORD self = GetCurrentProcessId();
    QHash<quint32, Prev> cur;
    QHash<quint32, Meta> metaNow;

    PROCESSENTRY32W e{sizeof e};
    for (BOOL ok = Process32FirstW(snap.get(), &e); ok; ok = Process32NextW(snap.get(), &e)) {
        if (e.th32ProcessID == 0) continue;
        ProcessInfo p;
        p.pid = e.th32ProcessID;
        p.parentPid = e.th32ParentProcessID;
        p.name = QString::fromWCharArray(e.szExeFile);
        p.hasWindow = windows.contains(p.pid);
        const auto h = makeHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid));
        if (h) {
            FILETIME c, x, k, u;
            if (GetProcessTimes(h.get(), &c, &x, &k, &u)) {
                p.created = u64(c);
                // Zyklen statt GetProcessTimes: dessen Zeitscheiben-Zaehlung ist unter Hyper-V/VBS bis zur Haelfte
                // zu niedrig. Zeitstempel je Prozess, weil ein Durchlauf selbst merklich dauern kann.
                ULONG64 cycles = 0;
                if (QueryProcessCycleTime(h.get(), &cycles)) {
                    const quint64 tsc = __rdtsc();
                    const auto it = m_prev.constFind(p.pid);
                    if (it != m_prev.cend() && it->created == p.created && tsc > it->tsc && cycles >= it->cycles)
                        p.cpuPercent = qMin(100.0, double(cycles - it->cycles) / (double(tsc - it->tsc) * cpus) * 100.0);
                    cur.insert(p.pid, {p.created, cycles, tsc});
                }
            }
            PROCESS_MEMORY_COUNTERS_EX m{};
            if (GetProcessMemoryInfo(h.get(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m)) {
                p.workingSet = m.WorkingSetSize;
                p.privateBytes = m.PrivateUsage;
            }
        }
        // Pfad und Versionsdaten aendern sich nicht und werden je Prozess nur einmal gelesen.
        const auto mt = m_meta.constFind(p.pid);
        Meta meta;
        if (mt != m_meta.cend() && mt->created == p.created) {
            meta = *mt;
        } else {
            meta.created = p.created;
            if (h) {
                wchar_t path[2048];
                DWORD n = DWORD(std::size(path));
                if (QueryFullProcessImageNameW(h.get(), 0, path, &n)) meta.path = QString::fromWCharArray(path, int(n));
            }
            if (!meta.path.isEmpty()) {
                const auto fi = fileInfo(meta.path);
                meta.description = fi.description;
                meta.company = fi.company;
            }
            meta.reason = p.pid == self ? QString("TITAN BOOST") : protectionReason(p.name, meta.path, winDir);
            if (meta.reason.isEmpty() && h) {
                BOOL critical = FALSE;
                if (IsProcessCritical(h.get(), &critical) && critical) meta.reason = "Kritischer Systemprozess";
            }
            meta.guarded = !meta.reason.isEmpty();
        }
        metaNow.insert(p.pid, meta);
        p.path = meta.path;
        p.description = meta.description;
        p.company = meta.company;
        p.isProtected = meta.guarded;
        p.protectReason = meta.reason;
        out << p;
    }
    m_prev = std::move(cur);
    m_meta = std::move(metaNow);
    return out;
}

Result requestClose(quint32 pid, quint64 created) {
    if (!created || processCreationTime(pid) != created) return Result::fail(tx("Das Programm läuft nicht mehr."), Result::Code::Gone);
    struct Ctx { DWORD pid; int sent; } ctx{pid, 0};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(p);
        DWORD wp = 0;
        GetWindowThreadProcessId(h, &wp);
        if (wp == c->pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER) && PostMessageW(h, WM_CLOSE, 0, 0)) ++c->sent;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.sent ? Result::success() : Result::fail(tx("Das Programm hat kein Fenster, das sich normal schließen lässt."));
}
} // namespace titan::win
