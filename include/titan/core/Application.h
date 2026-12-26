#pragma once
#include "titan/benchmark/BenchmarkEngine.h"
#include "titan/benchmark/PerformanceAnalyzer.h"
#include "titan/core/BackupManager.h"
#include "titan/core/Database.h"
#include "titan/core/SettingsManager.h"
#include "titan/core/Updater.h"
#include "titan/monitoring/FpsMonitor.h"
#include "titan/monitoring/MonitorService.h"
#include "titan/monitoring/TempGuard.h"
#include "titan/optimization/FpsAdvisor.h"
#include "titan/optimization/GameLibrary.h"
#include "titan/optimization/GamingOptimizer.h"
#include "titan/optimization/OptimizationEngine.h"
#include "titan/optimization/StartupManager.h"
#include <QObject>

namespace titan {

/// Besitzt alle Dienste und verbindet sie. Kennt keine Oberflaeche.
class Application : public QObject {
    Q_OBJECT
public:
    explicit Application(const QString& dataDir, const QString& updateUrl = Updater::defaultUrl());
    ~Application() override;
    static QString defaultDataDir();
    bool init(QString* error);
    void start();
    /// Nur Aufraeumen, z. B. aus dem Deinstallationsprogramm.
    BackupManager::Summary revertTemporary() { return backup.recover(); }

    void startRecording(const QString& name);
    qint64 stopRecording();
    bool autostart() const;
    Result setAutostart(bool on);

    const QString dataDir;
    Database db;
    SettingsManager settings;
    BackupManager backup;
    GameLibrary library;
    GamingOptimizer gaming;
    StartupManager startup;
    OptimizationEngine engine;
    MonitorService monitor;
    FpsMonitor fps;
    SessionRecorder recorder;
    BenchmarkEngine benchmark;
    Updater updater;
    BoostMeter meter;
    BackupManager::Summary recovered;

signals:
    /// Schnappschuss samt Frametimes des beobachteten Programms seit der letzten Messung.
    void sample(const titan::SystemSnapshot& s, const std::vector<float>& frames);
    void recordingChanged();
    void sessionSaved(qint64 id);
    /// Ein erkanntes Spiel wurde beendet und seine Sitzung gespeichert.
    void gameReport(qint64 id);
    void gpuHot(double celsius);

private:
    void onSnapshot(const SystemSnapshot& s);
    bool m_autoRecording = false;
    TempGuard m_gpuTemp;
};

} // namespace titan
