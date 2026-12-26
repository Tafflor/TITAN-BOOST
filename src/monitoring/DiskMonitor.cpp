#include "titan/monitoring/Monitors.h"
#include <algorithm>

namespace titan {
DiskMonitor::DiskMonitor(win::PdhQuery& q) : m_q(q) {
    m_idle = q.add(L"\\PhysicalDisk(_Total)\\% Idle Time");
    m_read = q.add(L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec");
    m_write = q.add(L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec");
}
DiskSample DiskMonitor::read() const {
    DiskSample s;
    if (auto v = m_q.value(m_idle)) s.active = std::clamp(100.0 - *v, 0.0, 100.0);
    s.readBps = m_q.value(m_read);
    s.writeBps = m_q.value(m_write);
    return s;
}
} // namespace titan
