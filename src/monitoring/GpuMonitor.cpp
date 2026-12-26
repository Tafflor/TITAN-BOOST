#include "titan/monitoring/Monitors.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <QMap>
#include <QRegularExpression>
#include <dxgi1_6.h>
#include <wrl/client.h>
// Von Microsoft dokumentierte WDDM-Schnittstelle, die auch der Task-Manager nutzt.
typedef LONG NTSTATUS;
#include <d3dkmthk.h>

using Microsoft::WRL::ComPtr;

namespace titan {
namespace {
/// NVIDIA Management Library, zur Laufzeit geladen und mit dem NVIDIA-Treiber ausgeliefert.
class Nvml {
public:
    using Dev = void*;
    Nvml() {
        m_dll = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m_dll) return;
        get(init, "nvmlInit_v2"); get(shutdown, "nvmlShutdown"); get(count, "nvmlDeviceGetCount_v2");
        get(handle, "nvmlDeviceGetHandleByIndex_v2"); get(name, "nvmlDeviceGetName"); get(temp, "nvmlDeviceGetTemperature");
        get(clock, "nvmlDeviceGetClockInfo"); get(power, "nvmlDeviceGetPowerUsage"); get(fan, "nvmlDeviceGetFanSpeed");
        m_ok = init && shutdown && count && handle && name && init() == 0;
        if (m_ok) Log::info("gpu", "NVML verfügbar");
    }
    ~Nvml() {
        if (m_ok) shutdown();
        if (m_dll) FreeLibrary(m_dll);
    }
    Nvml(const Nvml&) = delete;
    Nvml& operator=(const Nvml&) = delete;

    /// n-tes Geraet dieses Namens, damit zwei gleiche Karten getrennt bleiben.
    Dev find(const QString& wanted, int nth) const {
        unsigned n = 0;
        if (!m_ok || count(&n) != 0) return nullptr;
        for (unsigned i = 0; i < n; ++i) {
            Dev d = nullptr;
            char buf[96]{};
            if (handle(i, &d) == 0 && name(d, buf, sizeof buf) == 0
                && wanted.contains(QString::fromLatin1(buf).remove("NVIDIA ").trimmed(), Qt::CaseInsensitive) && nth-- == 0) return d;
        }
        return nullptr;
    }
    void fill(Dev d, GpuSample& s) const {
        unsigned v = 0;
        if (temp && temp(d, 0, &v) == 0) s.tempC = v;
        if (clock && clock(d, 0, &v) == 0) s.coreMhz = v;
        if (clock && clock(d, 2, &v) == 0) s.memMhz = v;
        if (power && power(d, &v) == 0) s.powerW = v / 1000.0;
        if (fan && fan(d, &v) == 0) s.fanPercent = v;
    }
private:
    template <class F> void get(F& f, const char* n) { f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m_dll, n))); }
    HMODULE m_dll = nullptr;
    bool m_ok = false;
    int (*init)() = nullptr;
    int (*shutdown)() = nullptr;
    int (*count)(unsigned*) = nullptr;
    int (*handle)(unsigned, Dev*) = nullptr;
    int (*name)(Dev, char*, unsigned) = nullptr;
    int (*temp)(Dev, int, unsigned*) = nullptr;
    int (*clock)(Dev, int, unsigned*) = nullptr;
    int (*power)(Dev, unsigned*) = nullptr;
    int (*fan)(Dev, unsigned*) = nullptr;
};

quint64 luidKey(const LUID& l) { return (quint64(quint32(l.HighPart)) << 32) | l.LowPart; }

struct Adapter {
    GpuSample base;
    quint64 luid = 0;
    D3DKMT_HANDLE kmt = 0;
    Nvml::Dev nv = nullptr;
};

template <class T>
bool kmtQuery(D3DKMT_HANDLE h, KMTQUERYADAPTERINFOTYPE type, T& data) {
    D3DKMT_QUERYADAPTERINFO q{};
    q.hAdapter = h;
    q.Type = type;
    q.pPrivateDriverData = &data;
    q.PrivateDriverDataSize = sizeof data;
    return D3DKMTQueryAdapterInfo(&q) >= 0;
}
} // namespace

std::optional<GpuEngineInstance> parseGpuInstance(const QString& n) {
    static const QRegularExpression re(R"(^(?:pid_(\d+)_)?luid_0x([0-9A-Fa-f]+)_0x([0-9A-Fa-f]+)_phys_\d+(?:_eng_(\d+)_engtype_(.*))?$)");
    const auto m = re.match(n);
    if (!m.hasMatch()) return std::nullopt;
    GpuEngineInstance g;
    g.pid = m.captured(1).toUInt();
    g.luid = (m.captured(2).toULongLong(nullptr, 16) << 32) | m.captured(3).toULongLong(nullptr, 16);
    if (m.hasCaptured(4)) g.engine = m.captured(4).toInt();
    g.type = m.captured(5);
    return g;
}

struct GpuMonitor::Impl {
    win::PdhQuery& q;
    PDH_HCOUNTER engines, dedicated, shared;
    Nvml nvml;
    ComPtr<IDXGIFactory1> factory;
    std::vector<Adapter> adapters;

    explicit Impl(win::PdhQuery& query) : q(query) {
        engines = q.add(L"\\GPU Engine(*)\\Utilization Percentage");
        dedicated = q.add(L"\\GPU Adapter Memory(*)\\Dedicated Usage");
        shared = q.add(L"\\GPU Adapter Memory(*)\\Shared Usage");
        enumerate();
    }
    ~Impl() { clear(); }

    void clear() {
        for (auto& a : adapters) if (a.kmt) { D3DKMT_CLOSEADAPTER c{a.kmt}; D3DKMTCloseAdapter(&c); }
        adapters.clear();
    }

    void enumerate() {
        clear();
        factory.Reset();
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
        QMap<QString, int> seen;
        ComPtr<IDXGIAdapter1> ad;
        for (UINT i = 0; factory->EnumAdapters1(i, &ad) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            ad->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            Adapter a;
            a.luid = luidKey(desc.AdapterLuid);
            a.base.name = QString::fromWCharArray(desc.Description).trimmed();
            a.base.vramTotal = desc.DedicatedVideoMemory;
            switch (desc.VendorId) {
            case 0x10DE: a.base.vendor = "NVIDIA"; break;
            case 0x1002: case 0x1022: a.base.vendor = "AMD"; break;
            case 0x8086: a.base.vendor = "Intel"; break;
            case 0x5143: a.base.vendor = "Qualcomm"; break;
            default: a.base.vendor = QString("0x%1").arg(desc.VendorId, 4, 16, QChar('0'));
            }
            // Integrierte GPUs melden nur einen kleinen reservierten Bereich als eigenen Speicher.
            a.base.integrated = desc.DedicatedVideoMemory < 1024ull * 1024 * 1024;
            if (a.base.integrated) a.base.vramTotal = desc.DedicatedVideoMemory + desc.SharedSystemMemory;
            D3DKMT_OPENADAPTERFROMLUID open{};
            open.AdapterLuid = desc.AdapterLuid;
            if (D3DKMTOpenAdapterFromLuid(&open) >= 0) a.kmt = open.hAdapter;
            if (desc.VendorId == 0x10DE) a.nv = nvml.find(a.base.name, seen[a.base.name]++);
            adapters.push_back(a);
        }
    }

    std::vector<GpuSample> read() {
        if (!factory || !factory->IsCurrent()) enumerate();   // Treiberupdate oder neue GPU
        // Auslastung wie im Task-Manager: je Engine alle Prozesse summieren, dann die staerkste Engine.
        QMap<quint64, QMap<int, double>> load;
        for (const auto& [name, v] : q.values(engines))
            if (const auto g = parseGpuInstance(name)) load[g->luid][g->engine] += v;
        QMap<quint64, double> ded, shr;
        for (const auto& [name, v] : q.values(dedicated)) if (const auto g = parseGpuInstance(name)) ded[g->luid] += v;
        for (const auto& [name, v] : q.values(shared)) if (const auto g = parseGpuInstance(name)) shr[g->luid] += v;

        std::vector<GpuSample> out;
        for (const auto& a : adapters) {
            GpuSample s = a.base;
            if (load.contains(a.luid)) {
                double best = 0;
                for (double v : load[a.luid]) best = std::max(best, v);
                s.load = std::min(best, 100.0);
            }
            if (ded.contains(a.luid)) s.vramUsed = quint64(ded[a.luid] + (s.integrated ? shr.value(a.luid) : 0));
            if (a.kmt) {
                D3DKMT_ADAPTER_PERFDATA p{};
                if (kmtQuery(a.kmt, KMTQAITYPE_ADAPTERPERFDATA, p)) {
                    s.sensorSource = "Windows-Grafiktreiber (WDDM)";
                    if (p.Temperature > 0 && p.Temperature < 1500) s.tempC = p.Temperature / 10.0;
                    if (p.MemoryFrequency) s.memMhz = double(p.MemoryFrequency) / 1e6;
                    if (p.FanRPM) s.fanRpm = p.FanRPM;
                }
                D3DKMT_NODE_PERFDATA n{};
                if (kmtQuery(a.kmt, KMTQAITYPE_NODEPERFDATA, n) && n.Frequency) s.coreMhz = double(n.Frequency) / 1e6;
            }
            if (a.nv) { nvml.fill(a.nv, s); s.sensorSource = "NVIDIA NVML"; }
            if (!s.tempC && !s.coreMhz) s.sensorSource.clear();
            out.push_back(s);
        }
        return out;
    }
};

GpuMonitor::GpuMonitor(win::PdhQuery& q) : d(std::make_unique<Impl>(q)) {}
GpuMonitor::~GpuMonitor() = default;
std::vector<GpuSample> GpuMonitor::read() { return d->read(); }
} // namespace titan
