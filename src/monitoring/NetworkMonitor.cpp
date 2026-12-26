#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include "titan/monitoring/Monitors.h"

namespace titan {
NetSample NetworkMonitor::read() {
    NetSample s;
    MIB_IF_TABLE2* table = nullptr;
    if (GetIfTable2(&table) != NO_ERROR) return s;
    quint64 in = 0, out = 0;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const auto& r = table->Table[i];
        // Nur echte Hardware zaehlen, sonst zaehlen Filter- und VPN-Schichten doppelt.
        if (!r.InterfaceAndOperStatusFlags.HardwareInterface || r.OperStatus != IfOperStatusUp) continue;
        in += r.InOctets;
        out += r.OutOctets;
    }
    FreeMibTable(table);
    const quint64 now = GetTickCount64();
    if (m_time && now > m_time && in >= m_in && out >= m_out) {
        const double sec = double(now - m_time) / 1000.0;
        s.downBps = double(in - m_in) / sec;
        s.upBps = double(out - m_out) / sec;
    }
    m_in = in; m_out = out; m_time = now;
    return s;
}
} // namespace titan
