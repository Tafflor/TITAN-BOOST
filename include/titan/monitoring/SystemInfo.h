#pragma once
#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

namespace titan {
struct VolumeInfo { QString root, label, fileSystem; quint64 total = 0, free = 0; std::optional<bool> rotational; };   // true: HDD, false: SSD
struct SystemInfo {
    QString cpuName, windowsName, windowsBuild, mainboard, bios, computerType;
    int cores = 0, threads = 0;
    QStringList disks;      ///< Modell, Typ und Groesse
    QStringList ramModules; ///< Groesse, Takt, Steckplatz
};
/// Fragt WMI ab und dauert bis zu einige Sekunden, daher nur im Hintergrund aufrufen.
SystemInfo readSystemInfo();
QList<VolumeInfo> readVolumes();
quint64 uptimeSeconds();
QString formatBytes(double bytes);
QString formatNumber(double v, int decimals);   ///< deutsche Schreibweise
QString formatDuration(quint64 seconds);
} // namespace titan
