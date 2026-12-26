#pragma once
#include "titan/core/BackupManager.h"
#include "titan/core/SettingsManager.h"
#include "titan/optimization/GameLibrary.h"
#include <QObject>
#include <QTimer>

namespace titan {

/// Programme, die der Boost von selbst zurueckstellt: ueber 1 % CPU, hoechstens acht.
/// Ausgenommen sind geschuetzte Prozesse, das Spiel samt Ordner, TITAN BOOST sowie Sprach- und Aufnahmeprogramme.
QList<win::ProcessInfo> busyBackground(QList<win::ProcessInfo> all, const win::ProcessInfo& game, const QString& gameDir);

struct GameModeInfo { bool enabled = true; };
GameModeInfo readGameMode();
/// Aenderungsauftrag fuer den Windows-Spielmodus.
ChangeRequest gameModeRequest(bool on, const QString& session);

/// Ueberwacht Spielprozesse und wendet temporaere Optimierungen an.
/// Es werden nur Energieprofil und Prozessprioritaeten geaendert, nie Speicher oder Module eines Spiels.
class GamingOptimizer : public QObject {
    Q_OBJECT
public:
    GamingOptimizer(BackupManager& backup, SettingsManager& settings, GameLibrary& library, QObject* parent = nullptr);
    ~GamingOptimizer() override;
    void start();
    void refreshLibrary();
    const QList<Game>& games() const { return m_games; }
    bool gameRunning() const { return m_running; }
    const Game& currentGame() const { return m_game; }
    quint32 currentPid() const { return m_process.pid; }
    bool boosted() const { return !m_session.isEmpty(); }
    QStringList boostLog() const { return m_log; }
    /// Ist mindestens eine Optimierung ausgewaehlt? Sonst haette der Boost keine Wirkung.
    bool configured() const;
    /// Waehlt Hoechstleistung (falls vorhanden) und leicht erhoehte Spielprioritaet.
    void useRecommended();
    /// Schaltet den automatischen Start ein, auch fuer das laufende Spiel.
    void enableAutomatic();
    void boostNow();
    void endBoost();

signals:
    void libraryChanged();
    void gameStarted(const QString& name, quint32 pid, bool boosted);
    void gameEnded(const QString& name);
    void boostChanged();

private:
    struct Found { bool valid = false; Game game; win::ProcessInfo process; };
    void scan();
    void onScan(const Found& f);
    BackupManager& m_backup;
    SettingsManager& m_settings;
    GameLibrary& m_library;
    QTimer m_timer;
    QList<Game> m_games;
    std::shared_ptr<win::ProcessSampler> m_sampler = std::make_shared<win::ProcessSampler>();
    bool m_scanning = false, m_running = false, m_boosting = false;
    Game m_game;
    win::ProcessInfo m_process;
    QString m_session;
    QStringList m_log;
};

} // namespace titan
