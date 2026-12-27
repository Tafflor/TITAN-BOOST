#pragma once
#include "titan/core/Language.h"
#include "titan/benchmark/PerformanceAnalyzer.h"
#include <QObject>
#include <functional>
#include <optional>

namespace titan {

/// Findet echte FPS-Bremsen. Nennt nie einen erwarteten FPS-Gewinn, weil der je nach Spiel und PC verschieden ist.
namespace fpsadvice {
struct Item { QString title, detail; bool brake = true; QString link; };   ///< link: Windows-Einstellungsseite oder leer
struct Hardware { QStringList ramParts; int ramSpeed = 0, hz = 0, maxHz = 0; bool recording = false; };

/// Nenntakt aus der Teilenummer, z. B. "F4-3200C16-16GTZR" = 3200. Unbekannte Teile bleiben leer.
std::optional<int> ratedRamSpeed(const QString& part);
/// Fragt Windows ab, daher nur im Hintergrund aufrufen.
Hardware readHardware();
QList<Item> fromHardware(const Hardware& h);
/// Was begrenzt das laufende Spiel? hz: Bildwiederholrate des Monitors.
std::optional<Item> fromGame(double avgFps, std::optional<double> gpuLoad, std::optional<double> cpuLoad, int hz);
}

/// Misst die Wirkung des Boosts ehrlich: sechs Vergleiche ohne/mit, die Reihenfolge wechselt. Zaehlt nur Zeit, in der das Spiel im Vordergrund ist.
class BoostMeter : public QObject {
    Q_OBJECT
public:
    enum State { Idle, Running, Done, Aborted };
    struct Result { FrameStats off, on; double percent = 0; bool clear = false, same = false; };   ///< clear: eindeutiger Unterschied, same: verlaesslich fast gleich
    static constexpr double kEnterMs = 10000, kSettleMs = 2000, kPhaseMs = 10000;   ///< kEnterMs: Wartezeit nach jedem Wechsel ins Spiel
    static constexpr int kPairs = 6, kPhases = 2 * kPairs;
    /// ohne, mit, mit, ohne, ohne, mit, ... damit ein Trend im Spielverlauf keine Seite bevorzugt.
    static constexpr bool withBoost(int phase) { return (phase % 2 == 1) != (phase / 2 % 2 == 1); }
    BoostMeter(std::function<void(bool)> setBoost, std::function<bool()> boosted, QObject* parent = nullptr)
        : QObject(parent), m_set(std::move(setBoost)), m_boosted(std::move(boosted)) {}
    void start();
    void cancel(const QString& reason = tx("Messung abgebrochen."));
    void add(const std::vector<float>& frames, bool gameInForeground);
    State state() const { return m_state; }
    int percentDone() const;
    const Result& result() const { return m_result; }
    QString text() const;
signals:
    void changed();
    void finished();
private:
    std::function<void(bool)> m_set;
    std::function<bool()> m_boosted;
    State m_state = Idle;
    QString m_reason;
    int m_phase = 0;
    double m_ms = 0, m_wait = 0;
    bool m_before = false;
    std::vector<float> m_frames[kPhases];
    Result m_result;
};

} // namespace titan
