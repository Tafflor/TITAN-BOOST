#include "titan/core/Language.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <windns.h>
#include "titan/optimization/NetworkAnalyzer.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include <QElapsedTimer>
#include <algorithm>
#include <numeric>

namespace titan {
namespace {
struct Wsa {
    Wsa() { WSADATA d; ok = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
    ~Wsa() { if (ok) WSACleanup(); }
    bool ok = false;
};
QString addr(const SOCKET_ADDRESS& a) {
    wchar_t buf[128];
    DWORD n = DWORD(std::size(buf));
    return WSAAddressToStringW(a.lpSockaddr, DWORD(a.iSockaddrLength), nullptr, buf, &n) == 0 ? QString::fromWCharArray(buf) : QString();
}
QString ms(double v) { return formatNumber(v, v < 10 ? 1 : 0) + " ms"; }
} // namespace

double PingStats::average() const { return times.empty() ? 0 : std::accumulate(times.begin(), times.end(), 0.0) / double(times.size()); }
double PingStats::minimum() const { return times.empty() ? 0 : *std::min_element(times.begin(), times.end()); }
double PingStats::maximum() const { return times.empty() ? 0 : *std::max_element(times.begin(), times.end()); }
double PingStats::jitter() const {
    if (times.size() < 2) return 0;
    double s = 0;
    for (size_t i = 1; i < times.size(); ++i) s += std::abs(times[i] - times[i - 1]);
    return s / double(times.size() - 1);
}

QList<AdapterInfo> NetworkAnalyzer::adapters() {
    Wsa wsa;
    QList<AdapterInfo> out;
    ULONG size = 32768;
    std::vector<BYTE> buf;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 4 && rc == ERROR_BUFFER_OVERFLOW; ++i) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &size);
    }
    if (rc != ERROR_SUCCESS) return out;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
        if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        AdapterInfo i;
        i.name = QString::fromWCharArray(a->FriendlyName);
        i.description = QString::fromWCharArray(a->Description);
        i.wireless = a->IfType == IF_TYPE_IEEE80211;
        i.type = i.wireless ? tx("WLAN") : a->IfType == IF_TYPE_ETHERNET_CSMACD ? "Ethernet" : a->IfType == IF_TYPE_TUNNEL ? tx("Tunnel") : tx("Sonstige");
        i.linkBps = a->ReceiveLinkSpeed == ~0ull ? 0 : a->ReceiveLinkSpeed;
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next)
            if (u->Address.lpSockaddr->sa_family == AF_INET && i.ipv4.isEmpty()) i.ipv4 = addr(u->Address);
        for (auto* g = a->FirstGatewayAddress; g; g = g->Next)
            if (g->Address.lpSockaddr->sa_family == AF_INET && i.gateway.isEmpty()) i.gateway = addr(g->Address);
        for (auto* d = a->FirstDnsServerAddress; d; d = d->Next) i.dns << addr(d->Address);
        out << i;
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& x, const auto& y) { return !x.gateway.isEmpty() && y.gateway.isEmpty(); });
    return out;
}

PingStats NetworkAnalyzer::ping(const QString& host, int count, const std::atomic_bool& cancel, const std::function<void(double)>& onReply) {
    Wsa wsa;
    PingStats s;
    s.target = host.trimmed();
    ADDRINFOW hints{}, *info = nullptr;
    hints.ai_family = AF_INET;
    if (s.target.isEmpty() || GetAddrInfoW(win::w(s.target), nullptr, &hints, &info) != 0 || !info) {
        s.error = tx("Der Name „") + s.target + tx("“ lässt sich nicht auflösen.");
        return s;
    }
    const IN_ADDR ip = reinterpret_cast<sockaddr_in*>(info->ai_addr)->sin_addr;
    FreeAddrInfoW(info);
    wchar_t text[64];
    InetNtopW(AF_INET, &ip, text, std::size(text));
    s.address = QString::fromWCharArray(text);
    const HANDLE icmp = IcmpCreateFile();
    if (icmp == INVALID_HANDLE_VALUE) { s.error = win::errorText(GetLastError()); return s; }
    char payload[32] = "TITAN";
    BYTE reply[sizeof(ICMP_ECHO_REPLY) + sizeof payload + 64];
    for (int i = 0; i < count && !cancel; ++i) {
        QElapsedTimer t;
        t.start();
        const DWORD n = IcmpSendEcho(icmp, ip.S_un.S_addr, payload, sizeof payload, nullptr, reply, sizeof reply, 1000);
        const double precise = double(t.nsecsElapsed()) / 1e6;
        ++s.sent;
        double value = -1;
        if (n && reinterpret_cast<ICMP_ECHO_REPLY*>(reply)->Status == IP_SUCCESS) {
            // Windows meldet nur ganze Millisekunden, die eigene Messung loest feiner auf.
            const double coarse = reinterpret_cast<ICMP_ECHO_REPLY*>(reply)->RoundTripTime;
            value = std::abs(precise - coarse) < 2.0 ? precise : coarse;
            s.times.push_back(value);
            ++s.received;
        }
        if (onReply) onReply(value);
        if (i + 1 < count) Sleep(value < 0 ? 0 : 200);
    }
    IcmpCloseHandle(icmp);
    return s;
}

std::optional<double> NetworkAnalyzer::dnsTime(const QString& name) {
    std::vector<double> t;
    for (int i = 0; i < 3; ++i) {
        DNS_RECORDW* rec = nullptr;
        QElapsedTimer e;
        e.start();
        const auto rc = DnsQuery_W(win::w(name), DNS_TYPE_A, DNS_QUERY_BYPASS_CACHE, nullptr, reinterpret_cast<PDNS_RECORD*>(&rec), nullptr);
        if (rc == 0) t.push_back(double(e.nsecsElapsed()) / 1e6);
        if (rec) DnsRecordListFree(rec, DnsFreeRecordList);
    }
    if (t.empty()) return std::nullopt;
    std::sort(t.begin(), t.end());
    return t[t.size() / 2];
}

QList<NetFinding> NetworkAnalyzer::evaluate(const PingStats& gw, const PingStats& net, std::optional<double> dns, bool wireless) {
    QList<NetFinding> f;
    // Viele Router beantworten keine Pings. Antwortet das Internet, ist das kein Fehler.
    const bool gwKnown = gw.received > 0;
    if (!gwKnown && !net.received) {
        f << NetFinding{false, tx("Keine Verbindung"), tx("Weder Router noch Internet antworten. Prüfe Kabel, WLAN und Router.")};
    } else if (gwKnown && (gw.loss() > 1 || gw.average() > 15)) {
        f << NetFinding{false, tx("Problem im Heimnetz"), QString(tx("Der Router antwortet in %1 bei %2 % Verlust. %3")).arg(ms(gw.average())).arg(formatNumber(gw.loss(), 0))
            .arg(wireless ? tx("Ein LAN-Kabel oder ein Platz näher am Router hilft meist am stärksten.") : tx("Prüfe Kabel, Switch und Auslastung des Routers."))};
    } else if (gwKnown) {
        f << NetFinding{true, tx("Heimnetz in Ordnung"), QString(tx("Der Router antwortet in %1.")).arg(ms(gw.average()))};
    } else {
        f << NetFinding{true, tx("Router antwortet nicht auf Ping"), tx("Das ist bei vielen Geräten so eingestellt und kein Fehler.")};
    }
    if (net.received) {
        if (net.loss() > 1) f << NetFinding{false, QString(tx("%1 % Paketverlust")).arg(formatNumber(net.loss(), 1)), gwKnown && gw.loss() <= 1 ? tx("Der Verlust entsteht hinter deinem Router. Zuständig ist der Internetanbieter oder das Ziel.") : tx("In Spielen zeigt sich das als Ruckeln.")};
        else f << NetFinding{true, tx("Kein nennenswerter Paketverlust"), QString(tx("%1 von %2 Paketen beantwortet.")).arg(net.received).arg(net.sent)};
        if (net.average() > 80) f << NetFinding{false, tx("Hohe Latenz: ") + ms(net.average()), tx("Für schnelle Onlinespiele sind weniger als 50 ms gut. Wähle Server in deiner Nähe.")};
        else f << NetFinding{true, tx("Latenz: ") + ms(net.average()), tx("Das ist für Onlinespiele geeignet.")};
        if (net.jitter() > 15) f << NetFinding{false, tx("Schwankende Latenz: ") + ms(net.jitter()), tx("Oft lastet ein Download oder Upload die Leitung aus.")};
    } else if (gwKnown) {
        f << NetFinding{false, tx("Ziel antwortet nicht"), net.error.isEmpty() ? tx("Der Router ist erreichbar, das Ziel nicht. Manche Server blockieren Pings, teste ein anderes Ziel.") : net.error};
    }
    if (!dns) f << NetFinding{false, tx("DNS antwortet nicht"), tx("Namen lassen sich nicht auflösen. Prüfe die DNS-Server deines Adapters.")};
    else if (*dns > 100) f << NetFinding{false, tx("DNS ist langsam: ") + ms(*dns), tx("Das verzögert Verbindungsaufbau und Webseiten, nicht den Ping im Spiel.")};
    else f << NetFinding{true, tx("DNS antwortet in ") + ms(*dns), tx("Das ist unauffällig.")};
    return f;
}

NetworkReport NetworkAnalyzer::diagnose(const QString& target, const std::atomic_bool& cancel, const std::function<void(double)>& onReply) {
    NetworkReport r;
    const auto list = adapters();
    if (!list.isEmpty() && !list.first().gateway.isEmpty()) r.gateway = ping(list.first().gateway, 10, cancel);
    r.internet = ping(target, 30, cancel, onReply);
    r.dnsMs = dnsTime("www.microsoft.com");
    r.findings = evaluate(r.gateway, r.internet, r.dnsMs, !list.isEmpty() && list.first().wireless);
    return r;
}
} // namespace titan
