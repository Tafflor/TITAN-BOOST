#include "titan/monitoring/Monitors.h"
#include <QStringList>
#include <algorithm>

namespace titan {
CpuMonitor::CpuMonitor(win::PdhQuery& q) : m_q(q) {
    // "Utility" ist der Wert, den auch der Task-Manager zeigt.
    m_load = q.add(L"\\Processor Information(_Total)\\% Processor Utility");
    if (!m_load) m_load = q.add(L"\\Processor Information(_Total)\\% Processor Time");
    // Mit aktivem Hyper-V oder VBS zaehlt "% Processor Time" deutlich zu wenig, "Utility" stimmt.
    m_cores = q.add(L"\\Processor Information(*)\\% Processor Utility");
    if (!m_cores) m_cores = q.add(L"\\Processor Information(*)\\% Processor Time");
    m_perf = q.add(L"\\Processor Information(_Total)\\% Processor Performance");
    m_freq = q.add(L"\\Processor Information(_Total)\\Processor Frequency");
    m_temp = q.add(L"\\Thermal Zone Information(*)\\Temperature");
}

CpuSample CpuMonitor::read() const {
    CpuSample s;
    if (auto v = m_q.value(m_load)) s.load = std::clamp(*v, 0.0, 100.0);
    const auto perf = m_q.value(m_perf), freq = m_q.value(m_freq);
    if (perf && freq && *freq > 0) s.mhz = *freq * *perf / 100.0;
    std::vector<std::pair<int, double>> cores;
    for (const auto& [name, v] : m_q.values(m_cores)) {
        if (name.contains("_Total")) continue;
        const auto p = name.split(',');
        if (p.size() == 2) cores.emplace_back(p[0].toInt() * 1000 + p[1].toInt(), std::clamp(v, 0.0, 100.0));
    }
    std::sort(cores.begin(), cores.end());
    for (const auto& c : cores) s.cores.push_back(c.second);
    for (const auto& [name, kelvin] : m_q.values(m_temp)) {
        const double c = kelvin - 273.15;
        if (c > 10 && c < 125 && c > s.tempC.value_or(0)) s.tempC = c;
    }
    return s;
}
} // namespace titan
