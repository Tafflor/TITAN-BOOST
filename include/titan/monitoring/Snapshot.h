#pragma once
#include <QMetaType>
#include <QString>
#include <optional>
#include <vector>

namespace titan {
/// Nicht verfuegbare Sensoren bleiben leer und werden nie geschaetzt.
struct CpuSample { std::optional<double> load, mhz, tempC; std::vector<double> cores; };
struct RamSample { quint64 total = 0, available = 0, used = 0, commitUsed = 0, commitLimit = 0, cached = 0; double load = 0; };
struct GpuSample {
    QString name, vendor, sensorSource;
    bool integrated = false;
    quint64 vramTotal = 0;
    std::optional<quint64> vramUsed;
    std::optional<double> load, tempC, coreMhz, memMhz, powerW, fanPercent, fanRpm;
};
struct DiskSample { std::optional<double> active, readBps, writeBps; };
struct NetSample { double downBps = 0, upBps = 0; };
struct SystemSnapshot {
    qint64 timestampMs = 0;
    CpuSample cpu;
    RamSample ram;
    std::vector<GpuSample> gpus;
    DiskSample disk;
    NetSample net;
    /// Die GPU mit dem meisten eigenen Speicher.
    const GpuSample* mainGpu() const {
        const GpuSample* best = nullptr;
        for (const auto& g : gpus) if (!best || g.vramTotal > best->vramTotal) best = &g;
        return best;
    }
};
} // namespace titan
Q_DECLARE_METATYPE(titan::SystemSnapshot)
