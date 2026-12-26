#include "titan/core/Language.h"
#include "titan/benchmark/BenchmarkEngine.h"
#include "titan/core/Logger.h"
#include "titan/platform/WinUtil.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStorageInfo>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <numeric>
#include <random>
#include <thread>
#include <vector>
#include <winevt.h>

namespace titan {
namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
std::atomic<double> g_sink;   // verhindert, dass der Compiler Arbeit wegoptimiert

struct VirtualBuffer {
    explicit VirtualBuffer(size_t n) : p(static_cast<char*>(VirtualAlloc(nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) {}
    ~VirtualBuffer() { if (p) VirtualFree(p, 0, MEM_RELEASE); }
    VirtualBuffer(const VirtualBuffer&) = delete;
    VirtualBuffer& operator=(const VirtualBuffer&) = delete;
    char* p;
};

/// Durchsatz einer Arbeitseinheit je Sekunde auf n Threads.
template <class Unit>
double throughput(int threads, double seconds, Unit unit) {
    std::vector<std::thread> pool;
    std::vector<double> rate(size_t(threads), 0.0);
    std::atomic_int ready{0};
    std::atomic_bool go{false};
    for (int i = 0; i < threads; ++i)
        pool.emplace_back([&, i] {
            unit();   // Aufwaermen
            ++ready;
            while (!go) std::this_thread::yield();
            const auto t = Clock::now();
            double work = 0, el = 0;
            do { work += unit(); el = since(t); } while (el < seconds);
            rate[size_t(i)] = work / el;
        });
    while (ready < threads) std::this_thread::yield();
    go = true;
    for (auto& t : pool) t.join();
    return std::accumulate(rate.begin(), rate.end(), 0.0);
}

double hashUnit() {   // Ganzzahl: SHA-256, Ergebnis in MB
    thread_local const QByteArray block(1 << 20, 'T');
    g_sink = double(quint8(QCryptographicHash::hash(block, QCryptographicHash::Sha256)[0]));
    return 1.048576;
}
double floatUnit() {  // Gleitkomma: Mandelbrot, Ergebnis in Millionen Iterationen
    qint64 iterations = 0;
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x) {
            const double cr = -2.0 + x * (2.6 / 64), ci = -1.2 + y * (2.4 / 48);
            double zr = 0, zi = 0;
            int i = 0;
            for (; i < 400 && zr * zr + zi * zi < 4; ++i) { const double t = zr * zr - zi * zi + cr; zi = 2 * zr * zi + ci; zr = t; }
            iterations += i;
        }
    g_sink = double(iterations);
    return double(iterations) / 1e6;
}

double copyRate(const VirtualBuffer& a, const VirtualBuffer& b, size_t n) {
    const auto t = Clock::now();
    double bytes = 0;
    do { std::memcpy(b.p, a.p, n); g_sink = b.p[n / 2]; bytes += double(n); } while (since(t) < 0.4);
    return bytes / since(t) / 1e9;
}

/// Zufaellige Zeigerkette ueber 128 MB, groesser als uebliche CPU-Caches.
struct Chain {
    static constexpr size_t kStride = 64 / sizeof(quint32), kNodes = (128u << 20) / 64;
    std::vector<quint32> next;
    quint32 pos = 0;
    Chain() : next(kNodes * kStride) {
        std::vector<quint32> order(kNodes);
        std::iota(order.begin(), order.end(), 0u);
        std::shuffle(order.begin(), order.end(), std::mt19937(42));
        for (size_t i = 0; i < kNodes; ++i) next[order[i] * kStride] = quint32(order[(i + 1) % kNodes] * kStride);
    }
    double latencyNs() {
        constexpr int n = 4'000'000;
        const auto t = Clock::now();
        for (int i = 0; i < n; ++i) pos = next[pos];
        g_sink = pos;
        return since(t) * 1e9 / n;
    }
};

struct DiskResult { std::vector<double> write, read, iops; QString error; };
DiskResult diskTest(const std::atomic_bool& cancel) {
    DiskResult r;
    constexpr qint64 fileSize = 256ll << 20;
    constexpr DWORD block = 1u << 20;
    const QString dir = QDir::tempPath();
    if (QStorageInfo(dir).bytesAvailable() < fileSize * 4) { r.error = tx("Zu wenig freier Speicherplatz für den Datenträgertest."); return r; }
    const QString path = QDir::toNativeSeparators(dir + QString("/titanboost_bench_%1.tmp").arg(GetCurrentProcessId()));
    // Ohne Windows-Cache, sonst wuerde der Arbeitsspeicher gemessen. Die Datei loescht sich beim Schliessen selbst.
    const auto h = win::makeHandle(CreateFileW(win::w(path), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                               FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, nullptr));
    if (!h) { r.error = tx("Testdatei nicht anlegbar: ") + win::errorText(GetLastError()); return r; }
    VirtualBuffer buf(block);
    std::mt19937_64 rng(7);
    for (DWORD i = 0; i < block; i += 8) { const quint64 v = rng(); std::memcpy(buf.p + i, &v, 8); }   // nicht komprimierbar
    const auto pass = [&](bool write) -> double {
        SetFilePointerEx(h.get(), {}, nullptr, FILE_BEGIN);
        const auto t = Clock::now();
        for (qint64 done = 0; done < fileSize; done += block) {
            DWORD n = 0;
            if (cancel) return 0;
            if (!(write ? WriteFile(h.get(), buf.p, block, &n, nullptr) : ReadFile(h.get(), buf.p, block, &n, nullptr)) || n != block) {
                r.error = win::errorText(GetLastError());
                return 0;
            }
        }
        return double(fileSize) / since(t) / 1e6;
    };
    for (int i = 0; i < 3 && r.error.isEmpty() && !cancel; ++i) r.write.push_back(pass(true));
    for (int i = 0; i < 3 && r.error.isEmpty() && !cancel; ++i) r.read.push_back(pass(false));
    for (int i = 0; i < 3 && r.error.isEmpty() && !cancel; ++i) {
        int ops = 0;
        const auto t = Clock::now();
        do {
            LARGE_INTEGER off;
            off.QuadPart = qint64(rng() % quint64(fileSize / 4096)) * 4096;
            DWORD n = 0;
            if (!SetFilePointerEx(h.get(), off, nullptr, FILE_BEGIN) || !ReadFile(h.get(), buf.p, 4096, &n, nullptr)) { r.error = win::errorText(GetLastError()); break; }
            ++ops;
        } while (since(t) < 0.7);
        r.iops.push_back(ops / since(t));
    }
    return r;
}
} // namespace

Metric BenchmarkEngine::summarize(Metric m, std::vector<double> s) {
    if (s.empty()) return m;
    std::sort(s.begin(), s.end());
    m.value = s.size() % 2 ? s[s.size() / 2] : (s[s.size() / 2 - 1] + s[s.size() / 2]) / 2;
    m.spreadPercent = m.value > 0 ? 100.0 * (s.back() - s.front()) / m.value : 0;
    return m;
}

BenchmarkRun BenchmarkEngine::run(const QString& label, const std::atomic_bool& cancel, const Progress& progress) {
    BenchmarkRun run;
    run.label = label;
    run.created = QDateTime::currentDateTime();
    const int threads = std::max(1, int(std::thread::hardware_concurrency()));
    const auto measure = [&](Metric m, int from, int to, const auto& fn) {
        std::vector<double> v;
        for (int i = 0; i < 3 && !cancel; ++i) {
            progress(from + (to - from) * i / 3, tx(m.name));
            v.push_back(fn());
        }
        if (!cancel) run.metrics << summarize(m, v);
    };
    measure({"cpu_int_1", "CPU Ganzzahl, 1 Kern", "MB/s"}, 0, 12, [] { return throughput(1, 0.8, hashUnit); });
    measure({"cpu_int_n", "CPU Ganzzahl, alle Kerne", "MB/s"}, 12, 24, [&] { return throughput(threads, 0.8, hashUnit); });
    measure({"cpu_fp_1", "CPU Gleitkomma, 1 Kern", tx("Mio. It/s")}, 24, 36, [] { return throughput(1, 0.8, floatUnit); });
    measure({"cpu_fp_n", "CPU Gleitkomma, alle Kerne", tx("Mio. It/s")}, 36, 48, [&] { return throughput(threads, 0.8, floatUnit); });
    if (!cancel) {
        constexpr size_t n = 256u << 20;
        VirtualBuffer a(n), b(n);
        if (a.p && b.p) {
            std::memset(a.p, 1, n);
            std::memset(b.p, 2, n);
            measure({"ram_copy", "RAM Kopierrate, 1 Kern", "GB/s"}, 48, 56, [&] { return copyRate(a, b, n); });
        } else run.notes << tx("RAM-Kopierrate: nicht genug freier Arbeitsspeicher.");
    }
    if (!cancel) {
        Chain chain;
        measure({"ram_latency", "RAM Latenz", "ns", false}, 56, 66, [&] { return chain.latencyNs(); });
    }
    if (!cancel) {
        progress(68, tx("Datenträger"));
        const auto d = diskTest(cancel);
        if (!d.error.isEmpty()) run.notes << tx("Datenträger: ") + d.error;
        else if (!cancel) {
            run.metrics << summarize({"disk_write", "Datenträger schreiben", "MB/s"}, d.write)
                        << summarize({"disk_read", "Datenträger lesen", "MB/s"}, d.read)
                        << summarize({"disk_iops", "Datenträger 4K zufällig lesen", "IOPS"}, d.iops);
        }
    }
    if (cancel) return {};
    progress(96, tx("Systemstartzeit"));
    QString why;
    if (const auto boot = bootSeconds(&why)) run.metrics << Metric{"boot", "Windows-Startzeit (letzter Start)", "s", false, *boot, 0};
    else run.notes << tx("Startzeit: ") + why;
    progress(100, tx("Fertig"));
    return run;
}

std::optional<double> BenchmarkEngine::bootSeconds(QString* why) {
    const EVT_HANDLE q = EvtQuery(nullptr, L"Microsoft-Windows-Diagnostics-Performance/Operational", L"*[System[EventID=100]]",
                                  EvtQueryChannelPath | EvtQueryReverseDirection);
    if (!q) {
        const DWORD e = GetLastError();
        if (why) *why = e == ERROR_ACCESS_DENIED ? QString(tx("Das Windows-Protokoll ist nur mit Administratorrechten lesbar.")) : win::errorText(e);
        return std::nullopt;
    }
    std::optional<double> out;
    EVT_HANDLE ev = nullptr;
    DWORD n = 0;
    if (EvtNext(q, 1, &ev, 2000, 0, &n) && n) {
        DWORD used = 0, props = 0;
        EvtRender(nullptr, ev, EvtRenderEventXml, 0, nullptr, &used, &props);
        std::vector<wchar_t> buf(used / sizeof(wchar_t) + 1, L'\0');
        if (EvtRender(nullptr, ev, EvtRenderEventXml, used, buf.data(), &used, &props)) {
            static const QRegularExpression re("Name=['\"]BootTime['\"]>(\\d+)<");
            const auto m = re.match(QString::fromWCharArray(buf.data()));
            if (m.hasMatch()) out = m.captured(1).toDouble() / 1000.0;
        }
        EvtClose(ev);
    }
    EvtClose(q);
    if (!out && why) *why = tx("Windows hat keine Startzeit protokolliert.");
    return out;
}

qint64 BenchmarkEngine::save(BenchmarkRun& run) {
    QJsonArray arr;
    for (const auto& m : run.metrics)
        arr.append(QJsonObject{{"key", m.key}, {"name", m.name}, {"unit", m.unit}, {"hib", m.higherIsBetter}, {"value", m.value}, {"spread", m.spreadPercent}});
    const QJsonObject o{{"metrics", arr}, {"notes", QJsonArray::fromStringList(run.notes)}};
    m_db.exec("INSERT INTO benchmarks(label,created,data) VALUES(?,?,?)",
              {run.label, run.created.toMSecsSinceEpoch(), QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact))}, &run.id);
    return run.id;
}
QList<BenchmarkRun> BenchmarkEngine::list() {
    QList<BenchmarkRun> out;
    for (const auto& r : m_db.query("SELECT * FROM benchmarks ORDER BY id DESC LIMIT 100")) {
        BenchmarkRun b{r["id"].toLongLong(), r["label"].toString(), QDateTime::fromMSecsSinceEpoch(r["created"].toLongLong()), {}, {}};
        const auto o = QJsonDocument::fromJson(r["data"].toString().toUtf8()).object();
        for (const auto& v : o["metrics"].toArray()) {
            const auto m = v.toObject();
            b.metrics << Metric{m["key"].toString(), m["name"].toString(), m["unit"].toString(), m["hib"].toBool(), m["value"].toDouble(), m["spread"].toDouble()};
        }
        for (const auto& v : o["notes"].toArray()) b.notes << v.toString();
        out << b;
    }
    return out;
}
void BenchmarkEngine::remove(qint64 id) { m_db.exec("DELETE FROM benchmarks WHERE id=?", {id}); }

QList<Comparison> BenchmarkEngine::compare(const BenchmarkRun& before, const BenchmarkRun& after) {
    QList<Comparison> out;
    for (const auto& a : after.metrics)
        for (const auto& b : before.metrics) {
            if (a.key != b.key || b.value <= 0 || a.value <= 0) continue;
            Comparison c{b, a};
            c.changePercent = a.higherIsBetter ? 100.0 * (a.value / b.value - 1) : 100.0 * (b.value / a.value - 1);
            const double noise = std::max(3.0, std::max(a.spreadPercent, b.spreadPercent));
            c.verdict = std::abs(c.changePercent) <= noise ? Comparison::Noise : c.changePercent > 0 ? Comparison::Better : Comparison::Worse;
            out << c;
        }
    return out;
}
} // namespace titan
