#pragma once
#include "titan/core/BackupManager.h"
#include <functional>
#include <optional>

namespace titan {

struct Finding {
    enum Severity { Good, Info, Suggestion, Warning };
    QString title, detail;
    Severity severity = Info;
    std::optional<ChangeRequest> change;   ///< nur rueckgaengig machbare Aenderungen
    bool preselected = false;
    QString page;                          ///< Seite, auf der man das Thema selbst regelt
};
struct BoostReport { QList<Finding> findings; int processes = 0, background = 0, startupItems = 0; quint64 tempBytes = 0; };

/// Analysiert das System fuer den Boost-Button. Die Analyse selbst aendert nichts.
class OptimizationEngine {
public:
    explicit OptimizationEngine(BackupManager& backup) : m_backup(backup) {}
    BoostReport analyze(const std::function<void(int, QString)>& progress);
    struct Outcome { QString session; int applied = 0; QStringList lines; };
    Outcome apply(const QList<ChangeRequest>& changes);
private:
    BackupManager& m_backup;
};

} // namespace titan
