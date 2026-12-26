#include "titan/core/SettingsManager.h"
#include <QMutexLocker>
#include <QUrl>
#include <algorithm>

namespace titan {
SettingsManager::SettingsManager(const QString& file) : m_settings(file, QSettings::IniFormat) {}

QVariant SettingsManager::get(const QString& k, const QVariant& d) const { QMutexLocker l(&m_mutex); return m_settings.value(k, d); }
void SettingsManager::set(const QString& k, const QVariant& v) { QMutexLocker l(&m_mutex); m_settings.setValue(k, v); }

int SettingsManager::updateIntervalMs() const { return std::clamp(get("monitor/interval", 1000).toInt(), 500, 5000); }
void SettingsManager::setUpdateIntervalMs(int ms) { set("monitor/interval", ms); }
bool SettingsManager::minimizeToTray() const { return get("ui/tray", false).toBool(); }
void SettingsManager::setMinimizeToTray(bool on) { set("ui/tray", on); }
QString SettingsManager::newsSeen() const { return get("update/news", "").toString(); }
void SettingsManager::setNewsSeen(const QString& v) { set("update/news", v); }
bool SettingsManager::checkUpdates() const { return get("update/check", true).toBool(); }
void SettingsManager::setCheckUpdates(bool on) { set("update/check", on); }
bool SettingsManager::overlay() const { return get("overlay/on", false).toBool(); }
void SettingsManager::setOverlay(bool on) { set("overlay/on", on); }
int SettingsManager::overlayCorner() const { return std::clamp(get("overlay/corner", 0).toInt(), 0, 3); }
void SettingsManager::setOverlayCorner(int c) { set("overlay/corner", c); }
bool SettingsManager::gameReport() const { return get("gaming/report", true).toBool(); }
void SettingsManager::setGameReport(bool on) { set("gaming/report", on); }
bool SettingsManager::tempWarning() const { return get("monitor/tempwarning", true).toBool(); }
void SettingsManager::setTempWarning(bool on) { set("monitor/tempwarning", on); }
int SettingsManager::tempLimit() const { return std::clamp(get("monitor/templimit", 85).toInt(), 60, 100); }
void SettingsManager::setTempLimit(int c) { set("monitor/templimit", c); }
bool SettingsManager::lightTheme() const { return get("ui/light", false).toBool(); }
void SettingsManager::setLightTheme(bool on) { set("ui/light", on); }
bool SettingsManager::english() const { return get("ui/english", false).toBool(); }
void SettingsManager::setEnglish(bool on) { set("ui/english", on); }
QString SettingsManager::pingTarget() const { return get("network/target", "1.1.1.1").toString(); }
void SettingsManager::setPingTarget(const QString& h) { set("network/target", h); }
bool SettingsManager::autoGameBoost() const { return get("gaming/auto", false).toBool(); }
void SettingsManager::setAutoGameBoost(bool on) { set("gaming/auto", on); }
bool SettingsManager::autoBoostAsked() const { return get("gaming/asked", false).toBool(); }
void SettingsManager::setAutoBoostAsked(bool on) { set("gaming/asked", on); }
bool SettingsManager::raiseGamePriority() const { return get("gaming/priority", false).toBool(); }
void SettingsManager::setRaiseGamePriority(bool on) { set("gaming/priority", on); }
bool SettingsManager::autoBackground() const { return get("gaming/autobg", raiseGamePriority()).toBool(); }
void SettingsManager::setAutoBackground(bool on) { set("gaming/autobg", on); }
QString SettingsManager::gamingPowerPlan() const { return get("gaming/powerplan", "").toString(); }
void SettingsManager::setGamingPowerPlan(const QString& g) { set("gaming/powerplan", g); }
QStringList SettingsManager::backgroundPrograms() const { return get("gaming/background", QStringList()).toStringList(); }
void SettingsManager::setBackgroundPrograms(const QStringList& n) { set("gaming/background", n); }

static QString gameKey(const QString& id) { return "games/" + QString::fromLatin1(QUrl::toPercentEncoding(id)); }
bool SettingsManager::gameEnabled(const QString& id) const { return get(gameKey(id), true).toBool(); }
void SettingsManager::setGameEnabled(const QString& id, bool on) { set(gameKey(id), on); }
} // namespace titan
