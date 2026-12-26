#include "titan/benchmark/PerformanceAnalyzer.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <functional>
#include <numeric>

namespace titan {
FrameStats computeFrameStats(std::vector<float> f) {
    std::erase_if(f, [](float v) { return !(v > 0); });
    FrameStats s;
    if (f.empty()) return s;
    s.frames = f.size();
    s.avgMs = std::accumulate(f.begin(), f.end(), 0.0) / double(f.size());
    s.avgFps = 1000.0 / s.avgMs;
    std::sort(f.begin(), f.end(), std::greater<>());
    const auto low = [&](double share) {
        const size_t n = std::max<size_t>(1, size_t(double(f.size()) * share));
        return 1000.0 * double(n) / std::accumulate(f.begin(), f.begin() + ptrdiff_t(n), 0.0);
    };
    s.low1 = low(0.01);
    s.low01 = low(0.001);
    return s;
}

quint64 countStutters(const std::vector<float>& frames) {
    quint64 n = 0;
    double usual = 0;
    int seen = 0, streak = 0;
    for (const float t : frames) {
        if (!(t > 0) || t > 1000) continue;
        const bool spike = seen >= 30 && t >= 2.5 * usual && t - usual >= 10;
        streak = spike ? streak + 1 : 0;
        n += spike && streak <= 3;
        if (streak > 10) { usual = t; streak = 0; continue; }   // die Bildrate hat sich dauerhaft geaendert, das ist kein Ruckeln
        const double v = spike ? std::min<double>(t, 1.5 * usual) : t;   // ein Ausreisser soll den Mittelwert kaum verschieben
        usual = seen ? usual + (v - usual) / std::min(seen + 1, 60) : v;
        ++seen;
    }
    return n;
}

namespace {
QJsonValue num(const std::optional<double>& v) { return v ? QJsonValue(qRound(*v * 100) / 100.0) : QJsonValue(); }
std::optional<double> opt(const QJsonValue& v) { return v.isDouble() ? std::optional(v.toDouble()) : std::nullopt; }
std::optional<double> mean(const std::vector<SessionSample>& s, std::optional<double> SessionSample::*m) {
    double sum = 0;
    int n = 0;
    for (const auto& x : s) if (x.*m) { sum += *(x.*m); ++n; }
    return n ? std::optional(sum / n) : std::nullopt;
}
}

void SessionRecorder::start(const QString& game, bool boosted) {
    m_session = {};
    m_session.game = game;
    m_session.boosted = boosted;
    m_session.started = QDateTime::currentDateTime();
    m_frames.clear();
    m_active = true;
}
qint64 SessionRecorder::elapsedSeconds() const { return m_active ? m_session.started.secsTo(QDateTime::currentDateTime()) : 0; }

void SessionRecorder::add(const SystemSnapshot& s, const std::vector<float>& frames) {
    if (!m_active) return;
    if (m_frames.size() + frames.size() < 12'000'000) m_frames.insert(m_frames.end(), frames.begin(), frames.end());
    SessionSample x;
    x.t = double(m_session.started.msecsTo(QDateTime::currentDateTime())) / 1000.0;
    if (!frames.empty()) {
        const auto st = computeFrameStats(frames);
        x.fps = st.avgFps;
        x.frameMs = st.avgMs;
    }
    x.cpu = s.cpu.load;
    x.ram = s.ram.load;
    x.cpuTemp = s.cpu.tempC;
    if (const auto* g = s.mainGpu()) {
        x.gpu = g->load;
        x.gpuTemp = g->tempC;
        if (g->vramUsed && g->vramTotal) x.vram = 100.0 * double(*g->vramUsed) / double(g->vramTotal);
    }
    m_session.series.push_back(x);
}

qint64 SessionRecorder::finish() {
    if (!m_active) return 0;
    m_active = false;
    m_session.ended = QDateTime::currentDateTime();
    if (m_session.started.secsTo(m_session.ended) < 10 || m_session.series.empty()) return 0;
    QJsonObject stats;
    if (!m_frames.empty()) {
        stats["stutters"] = double(countStutters(m_frames));
        const auto f = computeFrameStats(std::move(m_frames));
        stats["frames"] = double(f.frames);
        stats["avgFps"] = f.avgFps;
        stats["avgMs"] = f.avgMs;
        stats["low1"] = f.low1;
        stats["low01"] = f.low01;
    }
    m_frames = {};
    const auto& all = m_session.series;
    stats["cpu"] = num(mean(all, &SessionSample::cpu));
    stats["gpu"] = num(mean(all, &SessionSample::gpu));
    stats["ram"] = num(mean(all, &SessionSample::ram));
    std::optional<double> hot;
    for (const auto& x : all) if (x.gpuTemp) hot = std::max(hot.value_or(0), *x.gpuTemp);
    stats["gpuTempMax"] = num(hot);
    // Lange Sitzungen auf hoechstens 1200 gemittelte Punkte verdichten.
    const size_t step = (all.size() + 1199) / 1200;
    QJsonArray series;
    for (size_t i = 0; i < all.size(); i += step) {
        const std::vector<SessionSample> part(all.begin() + ptrdiff_t(i), all.begin() + ptrdiff_t(std::min(all.size(), i + step)));
        series.append(QJsonArray{part.front().t, num(mean(part, &SessionSample::fps)), num(mean(part, &SessionSample::frameMs)),
            num(mean(part, &SessionSample::cpu)), num(mean(part, &SessionSample::gpu)), num(mean(part, &SessionSample::ram)),
            num(mean(part, &SessionSample::vram)), num(mean(part, &SessionSample::cpuTemp)), num(mean(part, &SessionSample::gpuTemp))});
    }
    qint64 id = 0;
    m_db.exec("INSERT INTO game_sessions(game,started,ended,boosted,stats,series) VALUES(?,?,?,?,?,?)",
              {m_session.game, m_session.started.toMSecsSinceEpoch(), m_session.ended.toMSecsSinceEpoch(), m_session.boosted ? 1 : 0,
               QString::fromUtf8(QJsonDocument(stats).toJson(QJsonDocument::Compact)), QString::fromUtf8(QJsonDocument(series).toJson(QJsonDocument::Compact))}, &id);
    return id;
}

GameSession SessionRecorder::fromRow(const QVariantMap& r, bool withSeries) const {
    GameSession s;
    s.id = r["id"].toLongLong();
    s.game = r["game"].toString();
    s.started = QDateTime::fromMSecsSinceEpoch(r["started"].toLongLong());
    s.ended = QDateTime::fromMSecsSinceEpoch(r["ended"].toLongLong());
    s.boosted = r["boosted"].toBool();
    const auto o = QJsonDocument::fromJson(r["stats"].toString().toUtf8()).object();
    if (o.contains("avgFps"))
        s.frames = FrameStats{quint64(o["frames"].toDouble()), o["avgFps"].toDouble(), o["avgMs"].toDouble(), o["low1"].toDouble(), o["low01"].toDouble()};
    if (o.contains("stutters")) s.stutters = quint64(o["stutters"].toDouble());
    s.avgCpu = opt(o["cpu"]);
    s.avgGpu = opt(o["gpu"]);
    s.avgRam = opt(o["ram"]);
    s.maxGpuTemp = opt(o["gpuTempMax"]);
    if (withSeries)
        for (const auto& v : QJsonDocument::fromJson(r["series"].toString().toUtf8()).array()) {
            const auto a = v.toArray();
            s.series.push_back({a[0].toDouble(), opt(a[1]), opt(a[2]), opt(a[3]), opt(a[4]), opt(a[5]), opt(a[6]), opt(a[7]), opt(a[8])});
        }
    return s;
}
QList<GameSession> SessionRecorder::list(bool withSeries) {
    QList<GameSession> out;
    const QString cols = withSeries ? "*" : "id,game,started,ended,boosted,stats";
    for (const auto& r : m_db.query("SELECT " + cols + " FROM game_sessions ORDER BY id DESC LIMIT 200")) out << fromRow(r, withSeries);
    return out;
}
std::optional<GameSession> SessionRecorder::load(qint64 id) {
    const auto rows = m_db.query("SELECT * FROM game_sessions WHERE id=?", {id});
    return rows.isEmpty() ? std::nullopt : std::optional(fromRow(rows.first(), true));
}
std::optional<GameSession> SessionRecorder::previous(const GameSession& s) {
    for (const auto& r : m_db.query("SELECT id,game,started,ended,boosted,stats FROM game_sessions WHERE game=? AND id<? ORDER BY id DESC LIMIT 20", {s.game, s.id}))
        if (auto p = fromRow(r, false); p.frames) return p;
    return std::nullopt;
}
void SessionRecorder::remove(qint64 id) { m_db.exec("DELETE FROM game_sessions WHERE id=?", {id}); }
} // namespace titan
