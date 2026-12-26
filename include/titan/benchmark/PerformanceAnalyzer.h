#pragma once
#include "titan/core/Database.h"
#include "titan/monitoring/Snapshot.h"
#include <QDateTime>
#include <QJsonObject>
#include <optional>
#include <vector>

namespace titan {

struct FrameStats {
    quint64 frames = 0;
    double avgFps = 0, avgMs = 0;
    double low1 = 0;    ///< mittlere FPS der langsamsten 1 % aller Bilder
    double low01 = 0;   ///< mittlere FPS der langsamsten 0,1 %
};
FrameStats computeFrameStats(std::vector<float> frameTimesMs);
/// Bilder, die mindestens 2,5-mal so lange dauern wie zuletzt ueblich und mindestens 10 ms laenger.
/// Pausen ueber einer Sekunde sind Ladezeiten und zaehlen nicht.
quint64 countStutters(const std::vector<float>& frameTimesMs);

struct SessionSample { double t = 0; std::optional<double> fps, frameMs, cpu, gpu, ram, vram, cpuTemp, gpuTemp; };
struct GameSession {
    qint64 id = 0;
    QString game;
    QDateTime started, ended;
    bool boosted = false;
    std::optional<FrameStats> frames;     ///< leer, wenn keine FPS messbar waren
    std::optional<double> avgCpu, avgGpu, avgRam, maxGpuTemp;
    std::optional<quint64> stutters;      ///< fehlt bei Sitzungen aus aelteren Versionen
    std::vector<SessionSample> series;
};

/// Zeichnet eine Sitzung auf und speichert sie in der Datenbank.
class SessionRecorder {
public:
    explicit SessionRecorder(Database& db) : m_db(db) {}
    bool active() const { return m_active; }
    QString name() const { return m_session.game; }
    qint64 elapsedSeconds() const;
    void start(const QString& game, bool boosted);
    void markBoosted() { m_session.boosted = true; }
    void add(const SystemSnapshot& s, const std::vector<float>& frames);
    /// Sitzungen unter 10 Sekunden werden verworfen (Rueckgabe 0).
    qint64 finish();
    QList<GameSession> list(bool withSeries = false);
    std::optional<GameSession> load(qint64 id);
    /// Die vorige Sitzung desselben Spiels, in der FPS gemessen wurden.
    std::optional<GameSession> previous(const GameSession& s);
    void remove(qint64 id);
private:
    GameSession fromRow(const QVariantMap& r, bool withSeries) const;
    Database& m_db;
    bool m_active = false;
    GameSession m_session;
    std::vector<float> m_frames;
};

} // namespace titan
