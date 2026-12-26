#include "titan/core/Language.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include "titan/platform/Wmi.h"
#include <QLocale>
#include <QStorageInfo>
#include <winioctl.h>

namespace titan {
QString formatBytes(double b) {
    static const char* u[] = {"B", "KB", "MB", "GB", "TB"};
    int i = 0;
    while (b >= 1024 && i < 4) { b /= 1024; ++i; }
    return numberLocale().toString(b, 'f', i < 3 ? 0 : 1) + " " + u[i];
}
QString formatDuration(quint64 s) {
    const quint64 d = s / 86400, h = s / 3600 % 24, m = s / 60 % 60;
    if (d) return QString(tx("%1 T %2 Std %3 Min")).arg(d).arg(h).arg(m);
    if (h) return QString(tx("%1 Std %2 Min")).arg(h).arg(m);
    return m ? QString(tx("%1 Min %2 s")).arg(m).arg(s % 60) : QString("%1 s").arg(s);
}
QString formatNumber(double v, int d) { return numberLocale().toString(v, 'f', d); }
quint64 uptimeSeconds() { return GetTickCount64() / 1000; }

/// Fragt das Laufwerk, ob es Suchzeiten hat. Braucht keine Administratorrechte.
static std::optional<bool> isRotational(const QString& root) {
    if (root.size() < 2 || root[1] != ':') return {};
    const auto h = win::makeHandle(CreateFileW(win::w("\\\\.\\" + root.left(2)), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    STORAGE_PROPERTY_QUERY q{StorageDeviceSeekPenaltyProperty, PropertyStandardQuery, {}};
    DEVICE_SEEK_PENALTY_DESCRIPTOR d{};
    DWORD n = 0;
    if (!h || !DeviceIoControl(h.get(), IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &d, sizeof d, &n, nullptr) || n < sizeof d) return {};
    return d.IncursSeekPenalty != FALSE;
}

QList<VolumeInfo> readVolumes() {
    QList<VolumeInfo> out;
    for (const auto& v : QStorageInfo::mountedVolumes()) {
        if (!v.isValid() || !v.isReady() || GetDriveTypeW(win::w(v.rootPath())) != DRIVE_FIXED) continue;
        out << VolumeInfo{v.rootPath(), v.name(), QString::fromLatin1(v.fileSystemType()), quint64(v.bytesTotal()), quint64(v.bytesAvailable()), isRotational(v.rootPath())};
    }
    return out;
}

SystemInfo readSystemInfo() {
    SystemInfo s;
    const QString ns = "ROOT\\CIMV2";
    for (const auto& r : win::wmiQuery(ns, "SELECT Name,NumberOfCores,NumberOfLogicalProcessors FROM Win32_Processor",
                                       {"Name", "NumberOfCores", "NumberOfLogicalProcessors"})) {
        s.cpuName = r["Name"].toString().simplified();
        s.cores += r["NumberOfCores"].toInt();
        s.threads += r["NumberOfLogicalProcessors"].toInt();
    }
    for (const auto& r : win::wmiQuery(ns, "SELECT Caption FROM Win32_OperatingSystem", {"Caption"})) s.windowsName = r["Caption"].toString();
    const QString cv = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    s.windowsBuild = QString("%1 (Build %2.%3)").arg(win::regString(HKEY_LOCAL_MACHINE, cv, "DisplayVersion").value_or("–"),
        win::regString(HKEY_LOCAL_MACHINE, cv, "CurrentBuildNumber").value_or("–")).arg(win::regDword(HKEY_LOCAL_MACHINE, cv, "UBR").value_or(0));
    for (const auto& r : win::wmiQuery(ns, "SELECT Manufacturer,Product FROM Win32_BaseBoard", {"Manufacturer", "Product"}))
        s.mainboard = (r["Manufacturer"].toString() + " " + r["Product"].toString()).trimmed();
    for (const auto& r : win::wmiQuery(ns, "SELECT Manufacturer,SMBIOSBIOSVersion,ReleaseDate FROM Win32_BIOS",
                                       {"Manufacturer", "SMBIOSBIOSVersion", "ReleaseDate"})) {
        const QString d = r["ReleaseDate"].toString();
        s.bios = (r["Manufacturer"].toString() + " " + r["SMBIOSBIOSVersion"].toString()).trimmed();
        if (d.size() >= 8) s.bios += QString(" (%1.%2.%3)").arg(d.mid(6, 2), d.mid(4, 2), d.left(4));
    }
    // MSFT_PhysicalDisk kennt den Datentraegertyp, Win32_DiskDrive nicht.
    for (const auto& r : win::wmiQuery("ROOT\\Microsoft\\Windows\\Storage", "SELECT FriendlyName,MediaType,BusType,Size FROM MSFT_PhysicalDisk",
                                       {"FriendlyName", "MediaType", "BusType", "Size"})) {
        const int media = r["MediaType"].toInt(), bus = r["BusType"].toInt();
        const QString type = bus == 17 ? "NVMe-SSD" : media == 4 ? "SSD" : media == 3 ? "HDD" : tx("Datenträger");
        s.disks << QString("%1 · %2 · %3").arg(r["FriendlyName"].toString(), type, formatBytes(r["Size"].toString().toDouble()));
    }
    for (const auto& r : win::wmiQuery(ns, "SELECT Capacity,ConfiguredClockSpeed,DeviceLocator,Manufacturer FROM Win32_PhysicalMemory",
                                       {"Capacity", "ConfiguredClockSpeed", "DeviceLocator", "Manufacturer"}))
        s.ramModules << QString("%1 · %2 MT/s · %3").arg(formatBytes(r["Capacity"].toString().toDouble()))
                            .arg(r["ConfiguredClockSpeed"].toInt()).arg(r["DeviceLocator"].toString());
    return s;
}
} // namespace titan
