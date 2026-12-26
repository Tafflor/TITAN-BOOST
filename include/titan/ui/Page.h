#pragma once
#include "titan/core/Application.h"
#include "titan/ui/Widgets.h"
#include <QCheckBox>
#include <QScrollArea>
#include <QTimer>

namespace titan::ui {

/// Gemeinsame Basis aller Seiten: scrollbar, mit Titel, kennt ihren Sichtbarkeitszustand.
class Page : public QScrollArea {
    Q_OBJECT
public:
    Page(Application& app, const QString& title, const QString& subtitle, QWidget* parent = nullptr);
    virtual void activated() {}
    virtual void deactivated() {}
    virtual void onSample(const SystemSnapshot&, const std::vector<float>&) {}
signals:
    void navigate(const QString& pageId);
protected:
    /// Zeigt Fehler an und bietet bei fehlenden Rechten den Neustart als Administrator an.
    bool report(const Result& r);
    Application& app;
    QVBoxLayout* content;
    QHBoxLayout* titleRow;
};

/// Prozessliste mit Live-Werten, aktualisiert nur solange sie laeuft.
class ProcessTable : public QWidget {
    Q_OBJECT
public:
    enum Sort { ByCpu, ByRam };
    explicit ProcessTable(Sort s, QWidget* parent = nullptr);
    void start();
    void stop() { m_timer.stop(); }
signals:
    void updated(const QList<titan::win::ProcessInfo>& all);
private:
    void refresh();
    void closeSelected();
    Sort m_sort;
    QTimer m_timer;
    Table* m_table;
    QPushButton* m_close;
    QCheckBox* m_hideSystem;
    QList<win::ProcessInfo> m_shown;
    std::shared_ptr<win::ProcessSampler> m_sampler = std::make_shared<win::ProcessSampler>();
    bool m_busy = false;
    int m_samples = 0;
};

/// Zusammenfassung einer Spielsitzung mit Vergleich zur vorigen Runde.
void showReport(QWidget* parent, Application& app, qint64 session);

Page* createDashboard(Application& app);
Page* createBoostPage(Application& app);
Page* createGamingPage(Application& app);
Page* createCpuPage(Application& app);
Page* createRamPage(Application& app);
Page* createGpuPage(Application& app);
Page* createWindowsPage(Application& app);
Page* createStoragePage(Application& app);
Page* createCleanerPage(Application& app);
Page* createStartupPage(Application& app);
Page* createNetworkPage(Application& app);
Page* createMonitorPage(Application& app);
Page* createBenchmarkPage(Application& app);
Page* createRestorePage(Application& app);
Page* createSettingsPage(Application& app);

} // namespace titan::ui
