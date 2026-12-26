#pragma once
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <optional>
#include <vector>

namespace titan {

struct AdapterInfo {
    QString name, description, type, ipv4, gateway;
    QStringList dns;
    quint64 linkBps = 0;
    bool wireless = false;
};
struct PingStats {
    QString target, address, error;
    int sent = 0, received = 0;
    std::vector<double> times;   ///< ms
    double loss() const { return sent ? 100.0 * (sent - received) / sent : 0; }
    double average() const;
    double minimum() const;
    double maximum() const;
    double jitter() const;       ///< mittlere Abweichung aufeinanderfolgender Antworten
};
struct NetFinding { bool ok = true; QString title, detail; };
struct NetworkReport { PingStats gateway, internet; std::optional<double> dnsMs; QList<NetFinding> findings; };

class NetworkAnalyzer {
public:
    static QList<AdapterInfo> adapters();
    static PingStats ping(const QString& host, int count, const std::atomic_bool& cancel, const std::function<void(double)>& onReply = {});
    /// Dauer einer DNS-Abfrage ohne Zwischenspeicher.
    static std::optional<double> dnsTime(const QString& name);
    static NetworkReport diagnose(const QString& target, const std::atomic_bool& cancel, const std::function<void(double)>& onReply = {});
    static QList<NetFinding> evaluate(const PingStats& gateway, const PingStats& internet, std::optional<double> dnsMs, bool wireless);
};

} // namespace titan
