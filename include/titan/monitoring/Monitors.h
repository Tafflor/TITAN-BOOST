#pragma once
#include "titan/monitoring/Snapshot.h"
#include "titan/platform/PdhQuery.h"
#include <memory>

namespace titan {

class CpuMonitor {
public:
    explicit CpuMonitor(win::PdhQuery& q);
    CpuSample read() const;
private:
    win::PdhQuery& m_q;
    PDH_HCOUNTER m_load, m_cores, m_perf, m_freq, m_temp;
};

class RamMonitor {
public:
    RamSample read() const;
};

class GpuMonitor {
public:
    explicit GpuMonitor(win::PdhQuery& q);
    ~GpuMonitor();
    std::vector<GpuSample> read();
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

class DiskMonitor {
public:
    explicit DiskMonitor(win::PdhQuery& q);
    DiskSample read() const;
private:
    win::PdhQuery& m_q;
    PDH_HCOUNTER m_idle, m_read, m_write;
};

class NetworkMonitor {
public:
    NetSample read();
private:
    quint64 m_in = 0, m_out = 0, m_time = 0;
};

/// Zerlegt PDH-Instanznamen wie "pid_12_luid_0x0_0xD3F4_phys_0_eng_3_engtype_3D".
struct GpuEngineInstance { quint32 pid = 0; quint64 luid = 0; int engine = -1; QString type; };
std::optional<GpuEngineInstance> parseGpuInstance(const QString& name);

} // namespace titan
