#include "titan/monitoring/MonitorService.h"
#include "titan/monitoring/Monitors.h"
#include <QDateTime>
#include <QTimer>

namespace titan {
namespace {
class Worker : public QObject {
public:
    Worker(MonitorService* owner, int interval) : m_owner(owner), m_interval(interval) {}
    void begin() {
        m_cpu = std::make_unique<CpuMonitor>(m_query);
        m_gpu = std::make_unique<GpuMonitor>(m_query);
        m_disk = std::make_unique<DiskMonitor>(m_query);
        m_query.collect();   // Ratenzaehler brauchen zwei Messpunkte
        m_net.read();
        m_timer = new QTimer(this);
        m_timer->setTimerType(Qt::CoarseTimer);
        connect(m_timer, &QTimer::timeout, this, [this] { tick(); });
        m_timer->start(m_interval);
    }
    void setInterval(int ms) { if (m_timer) m_timer->setInterval(ms); }
private:
    void tick() {
        m_query.collect();
        SystemSnapshot s;
        s.timestampMs = QDateTime::currentMSecsSinceEpoch();
        s.cpu = m_cpu->read();
        s.ram = m_ram.read();
        s.gpus = m_gpu->read();
        s.disk = m_disk->read();
        s.net = m_net.read();
        emit m_owner->snapshot(s);
    }
    MonitorService* m_owner;
    int m_interval;
    QTimer* m_timer = nullptr;
    win::PdhQuery m_query;
    std::unique_ptr<CpuMonitor> m_cpu;
    std::unique_ptr<GpuMonitor> m_gpu;
    std::unique_ptr<DiskMonitor> m_disk;
    RamMonitor m_ram;
    NetworkMonitor m_net;
};
} // namespace

MonitorService::MonitorService(QObject* parent) : QObject(parent) { qRegisterMetaType<SystemSnapshot>(); }
MonitorService::~MonitorService() { stop(); }

void MonitorService::start(int intervalMs) {
    if (m_thread.isRunning()) return;
    auto* w = new Worker(this, intervalMs);
    w->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, w, [w] { w->begin(); });
    connect(&m_thread, &QThread::finished, w, &QObject::deleteLater);
    connect(this, &MonitorService::intervalRequested, w, [w](int ms) { w->setInterval(ms); });
    m_thread.setObjectName("TitanMonitor");
    m_thread.start(QThread::LowPriority);
}
void MonitorService::setInterval(int ms) { emit intervalRequested(ms); }
void MonitorService::stop() { m_thread.quit(); m_thread.wait(); }
} // namespace titan
