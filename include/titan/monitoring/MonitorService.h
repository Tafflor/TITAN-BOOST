#pragma once
#include "titan/monitoring/Snapshot.h"
#include <QObject>
#include <QThread>

namespace titan {
/// Misst in einem eigenen Thread und liefert Schnappschuesse per Signal.
class MonitorService : public QObject {
    Q_OBJECT
public:
    explicit MonitorService(QObject* parent = nullptr);
    ~MonitorService() override;
    void start(int intervalMs);
    void setInterval(int intervalMs);
    void stop();
signals:
    void snapshot(const titan::SystemSnapshot& s);
    void intervalRequested(int ms);
private:
    QThread m_thread;
};
} // namespace titan
