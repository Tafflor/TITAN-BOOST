#pragma once
#include <QHash>
#include <QMutex>
#include <QString>
#include <atomic>
#include <thread>
#include <vector>
#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>

namespace titan {

/// Misst Present-Aufrufe ueber Event Tracing for Windows. Es wird nichts in das Spiel geladen.
/// Erfasst DXGI (Direct3D 10/11/12) und Direct3D 9. Braucht Adminrechte oder die Gruppe
/// "Leistungsprotokollbenutzer".
class FpsMonitor {
public:
    enum class Status { Stopped, Running, AccessDenied, Failed };
    ~FpsMonitor();
    Status start();
    void stop();
    Status status() const { return m_status; }
    QString statusText() const;
    void setTarget(quint32 pid);
    quint32 target() const { return m_pid; }
    /// Frametimes in Millisekunden seit dem letzten Aufruf, von der aktivsten Swapchain.
    std::vector<float> takeFrames();

private:
    static void WINAPI onEvent(EVENT_RECORD* e);
    void present(quint64 swapChain, quint64 time100ns);
    struct Chain { quint64 last = 0; std::vector<float> frames; };
    std::atomic<Status> m_status{Status::Stopped};
    std::atomic<quint32> m_pid{0};
    QString m_error;
    TRACEHANDLE m_session = 0, m_trace = INVALID_PROCESSTRACE_HANDLE;
    std::thread m_thread;
    QMutex m_mutex;
    QHash<quint64, Chain> m_chains;
};

} // namespace titan
