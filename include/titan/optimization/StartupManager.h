#pragma once
#include "titan/core/BackupManager.h"
#include <QList>

namespace titan {

struct StartupItem {
    enum Source { RegistryRun, StartupFolder, ScheduledTask };
    Source source = RegistryRun;
    QString name, command, path, publisher, location, protectReason;
    bool enabled = true, needsAdmin = false;
    QString changeKind, changeTarget;   ///< Weg, auf dem BackupManager den Eintrag schaltet
};

/// Schaltet Eintraege ueber dieselben Windows-Mechanismen wie der Task-Manager.
/// Eintraege werden nie geloescht.
class StartupManager {
public:
    explicit StartupManager(BackupManager& backup) : m_backup(backup) {}
    QList<StartupItem> items() const;
    Result setEnabled(const StartupItem& item, bool on, const QString& session);
    static QJsonObject stateValue(const StartupItem& item, bool on);
    static bool approvedMeansEnabled(const QByteArray& data);
private:
    BackupManager& m_backup;
};

} // namespace titan
