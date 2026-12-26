#pragma once
#include "titan/core/BackupManager.h"

namespace titan {

/// Registry-Werte, begrenzt auf eine feste Positivliste.
class RegistryValueHandler : public IChangeHandler {
public:
    static QString makeTarget(const QString& root, const QString& path, const QString& name);
    static bool isAllowed(const QString& target);
    static QJsonObject binary(const QByteArray& data);
    static QJsonObject dword(quint32 v);
    static QJsonObject string(const QString& s);
    static QJsonObject absent();
    QString kind() const override { return "registry"; }
    ValueResult<QJsonObject> read(const QString& target) override;
    Result write(const QString& target, const QJsonObject& value) override;
};

class PowerPlanHandler : public IChangeHandler {
public:
    static QJsonObject plan(const QString& guid) { return {{"guid", guid}}; }
    QString kind() const override { return "powerplan"; }
    ValueResult<QJsonObject> read(const QString&) override;
    Result write(const QString&, const QJsonObject& value) override;
};

class TaskEnabledHandler : public IChangeHandler {
public:
    static QJsonObject enabled(bool on) { return {{"enabled", on}}; }
    QString kind() const override { return "task"; }
    ValueResult<QJsonObject> read(const QString& taskPath) override;
    Result write(const QString& taskPath, const QJsonObject& value) override;
};

/// Ziel ist "pid:erstellzeit:name", damit eine wiederverwendete PID nie getroffen wird.
class ProcessPriorityHandler : public IChangeHandler {
public:
    enum Level { BelowNormal, AboveNormal };
    static QString makeTarget(quint32 pid, quint64 created, const QString& name);
    static QJsonObject level(Level l);
    QString kind() const override { return "priority"; }
    ValueResult<QJsonObject> read(const QString& target) override;
    Result write(const QString& target, const QJsonObject& value) override;
};

void registerSystemHandlers(BackupManager& backup);

} // namespace titan
