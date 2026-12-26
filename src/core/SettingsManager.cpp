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
