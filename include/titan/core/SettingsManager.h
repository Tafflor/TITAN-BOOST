#pragma once
#include <QMutex>
#include <QSettings>
#include <QStringList>

namespace titan {

class SettingsManager {
public:
    explicit SettingsManager(const QString& file);

    int updateIntervalMs() const;               void setUpdateIntervalMs(int ms);
    bool minimizeToTray() const;                void setMinimizeToTray(bool on);
    /// Version, deren Neuheiten zuletzt gezeigt wurden.
    QString newsSeen() const;                   void setNewsSeen(const QString& version);
    bool checkUpdates() const;                  void setCheckUpdates(bool on);
    bool overlay() const;                       void setOverlay(bool on);
    int overlayCorner() const;                  void setOverlayCorner(int corner);
    bool gameReport() const;                    void setGameReport(bool on);
    bool tempWarning() const;                   void setTempWarning(bool on);
    int tempLimit() const;                      void setTempLimit(int celsius);
    bool lightTheme() const;                    void setLightTheme(bool on);
    bool english() const;                       void setEnglish(bool on);
    QString pingTarget() const;                 void setPingTarget(const QString& host);
    bool autoGameBoost() const;                 void setAutoGameBoost(bool on);
    /// Wurde schon gefragt, ob der Boost kuenftig automatisch starten soll?
    bool autoBoostAsked() const;                void setAutoBoostAsked(bool on);
    bool raiseGamePriority() const;             void setRaiseGamePriority(bool on);
    /// Rechenintensive Hintergrundprogramme beim Boost selbst erkennen. Ohne Angabe wie raiseGamePriority.
    bool autoBackground() const;                void setAutoBackground(bool on);
    QString gamingPowerPlan() const;            void setGamingPowerPlan(const QString& guid);
    /// Kleingeschriebene EXE-Namen, deren Prioritaet waehrend des Spielens gesenkt wird.
    QStringList backgroundPrograms() const;     void setBackgroundPrograms(const QStringList& names);
    bool gameEnabled(const QString& gameId) const;
    void setGameEnabled(const QString& gameId, bool on);

private:
    QVariant get(const QString& key, const QVariant& def) const;
    void set(const QString& key, const QVariant& v);
    mutable QMutex m_mutex;
    mutable QSettings m_settings;
};

} // namespace titan
