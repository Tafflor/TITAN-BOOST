#include "titan/monitoring/Monitors.h"
#include <psapi.h>

namespace titan {
RamSample RamMonitor::read() const {
    RamSample s;
    MEMORYSTATUSEX m{sizeof m};
    if (GlobalMemoryStatusEx(&m)) {
        s.total = m.ullTotalPhys;
        s.available = m.ullAvailPhys;
        s.used = s.total - s.available;
        s.load = s.total ? 100.0 * double(s.used) / double(s.total) : 0;
    }
    PERFORMANCE_INFORMATION p{sizeof p};
    if (GetPerformanceInfo(&p, sizeof p)) {
        s.commitUsed = quint64(p.CommitTotal) * p.PageSize;
        s.commitLimit = quint64(p.CommitLimit) * p.PageSize;
        s.cached = quint64(p.SystemCache) * p.PageSize;
    }
    return s;
}
} // namespace titan
