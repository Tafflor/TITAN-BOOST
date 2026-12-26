#include "titan/core/Language.h"
#include "titan/monitoring/FpsMonitor.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <QMutexLocker>
#include <cstring>

namespace titan {
namespace {
constexpr wchar_t kSession[] = L"TitanBoostPresentTrace";
constexpr GUID kDxgi{0xCA11C036, 0x0102, 0x4A2D, {0xA6, 0xAD, 0xF0, 0x3C, 0xFE, 0xD5, 0xD3, 0xC9}};
constexpr GUID kD3D9{0x783ACA0A, 0x790E, 0x4D7F, {0x84, 0x51, 0xAA, 0x85, 0x05, 0x11, 0xC6, 0xB9}};
constexpr USHORT kDxgiPresentStart = 42, kDxgiPresentMpoStart = 55, kD3D9PresentStart = 1;
constexpr quint32 kPresentTest = 0x1;   // DXGI_PRESENT_TEST zeigt kein Bild an

struct Props {
    EVENT_TRACE_PROPERTIES p;
    wchar_t name[64];
};
Props makeProps() {
    Props s{};
    s.p.Wnode.BufferSize = sizeof s;
    s.p.Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    s.p.Wnode.ClientContext = 1;   // QPC-Zeitstempel
    s.p.LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
    s.p.FlushTimer = 1;
    s.p.BufferSize = 64;
    s.p.LoggerNameOffset = offsetof(Props, name);
    return s;
}
} // namespace

FpsMonitor::~FpsMonitor() { stop(); }

FpsMonitor::Status FpsMonitor::start() {
    if (m_status == Status::Running) return m_status;
    stop();
    Props props = makeProps();
    ControlTraceW(0, kSession, &props.p, EVENT_TRACE_CONTROL_STOP);   // Rest eines Absturzes
    props = makeProps();
    ULONG rc = StartTraceW(&m_session, kSession, &props.p);
    if (rc != ERROR_SUCCESS) {
        m_session = 0;
        m_error = win::errorText(rc);
        m_status = rc == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::Failed;
        Log::info("fps", "ETW-Sitzung nicht möglich: " + m_error);
        return m_status;
    }
    // Nur die benoetigten Ereignisse, damit die Messung kaum Last erzeugt.
    const auto enable = [&](const GUID& provider, std::initializer_list<USHORT> ids) {
        // Windows verlangt hier die exakte Groesse.
        std::vector<BYTE> buf(sizeof(EVENT_FILTER_EVENT_ID) + (ids.size() - ANYSIZE_ARRAY) * sizeof(USHORT));
        auto* f = reinterpret_cast<EVENT_FILTER_EVENT_ID*>(buf.data());
        f->FilterIn = TRUE;
        f->Count = USHORT(ids.size());
        int i = 0;
        for (USHORT id : ids) f->Events[i++] = id;
        EVENT_FILTER_DESCRIPTOR d{};
        d.Ptr = ULONGLONG(f);
        d.Size = ULONG(buf.size());
        d.Type = EVENT_FILTER_TYPE_EVENT_ID;
        ENABLE_TRACE_PARAMETERS p{};
        p.Version = ENABLE_TRACE_PARAMETERS_VERSION_2;
        p.EnableFilterDesc = &d;
        p.FilterDescCount = 1;
        return EnableTraceEx2(m_session, &provider, EVENT_CONTROL_CODE_ENABLE_PROVIDER, TRACE_LEVEL_INFORMATION, 0, 0, 0, &p);
    };
    rc = enable(kDxgi, {kDxgiPresentStart, kDxgiPresentMpoStart});
    enable(kD3D9, {kD3D9PresentStart});

    EVENT_TRACE_LOGFILEW log{};
    log.LoggerName = const_cast<wchar_t*>(kSession);
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = &FpsMonitor::onEvent;
    log.Context = this;
    const bool enabled = rc == ERROR_SUCCESS;
    if (enabled) {
        m_trace = OpenTraceW(&log);
        if (m_trace == INVALID_PROCESSTRACE_HANDLE) rc = GetLastError();
    }
    if (rc != ERROR_SUCCESS) {
        m_error = QString(tx("%1 (Schritt %2)")).arg(win::errorText(rc), enabled ? "OpenTrace" : "EnableTrace");
        stop();
        m_status = rc == ERROR_ACCESS_DENIED ? Status::AccessDenied : Status::Failed;
        return m_status;
    }
    m_thread = std::thread([this] { ProcessTrace(&m_trace, 1, nullptr, nullptr); });
    m_status = Status::Running;
    Log::info("fps", "FPS-Messung über ETW gestartet");
    return m_status;
}

void FpsMonitor::stop() {
    if (m_session) {
        Props props = makeProps();
        ControlTraceW(m_session, nullptr, &props.p, EVENT_TRACE_CONTROL_STOP);
        m_session = 0;
    }
    if (m_trace != INVALID_PROCESSTRACE_HANDLE) { CloseTrace(m_trace); }
    if (m_thread.joinable()) m_thread.join();
    m_trace = INVALID_PROCESSTRACE_HANDLE;
    m_status = Status::Stopped;
}

QString FpsMonitor::statusText() const {
    switch (m_status.load()) {
    case Status::Running: return tx("FPS-Messung aktiv (Direct3D 9 bis 12)");
    case Status::AccessDenied: return tx("FPS-Messung braucht Administratorrechte");
    case Status::Failed: return tx("FPS-Messung nicht möglich: ") + m_error;
    default: return tx("FPS-Messung aus");
    }
}

void FpsMonitor::setTarget(quint32 pid) {
    if (m_pid.exchange(pid) == pid) return;
    QMutexLocker lock(&m_mutex);
    m_chains.clear();
}

void WINAPI FpsMonitor::onEvent(EVENT_RECORD* e) {
    auto* self = static_cast<FpsMonitor*>(e->UserContext);
    const auto& h = e->EventHeader;
    if (h.ProcessId != self->m_pid) return;
    const bool dxgi = IsEqualGUID(h.ProviderId, kDxgi) && (h.EventDescriptor.Id == kDxgiPresentStart || h.EventDescriptor.Id == kDxgiPresentMpoStart);
    const bool d3d9 = IsEqualGUID(h.ProviderId, kD3D9) && h.EventDescriptor.Id == kD3D9PresentStart;
    if (!dxgi && !d3d9) return;
    const USHORT ptr = (h.Flags & EVENT_HEADER_FLAG_32_BIT_HEADER) ? 4 : 8;
    if (e->UserDataLength < ptr + 4) return;
    quint64 chain = 0;
    quint32 flags = 0;
    std::memcpy(&chain, e->UserData, ptr);
    std::memcpy(&flags, static_cast<const BYTE*>(e->UserData) + ptr, 4);
    if (dxgi && (flags & kPresentTest)) return;
    self->present(chain, quint64(h.TimeStamp.QuadPart));
}

void FpsMonitor::present(quint64 id, quint64 t) {
    QMutexLocker lock(&m_mutex);
    Chain& c = m_chains[id];
    if (c.last && t > c.last && c.frames.size() < 200000) c.frames.push_back(float(double(t - c.last) / 10000.0));
    c.last = t;
}

std::vector<float> FpsMonitor::takeFrames() {
    QMutexLocker lock(&m_mutex);
    std::vector<float>* best = nullptr;
    for (auto& c : m_chains) if (!best || c.frames.size() > best->size()) best = &c.frames;
    std::vector<float> out = best ? std::move(*best) : std::vector<float>{};
    for (auto& c : m_chains) c.frames.clear();
    return out;
}
} // namespace titan
