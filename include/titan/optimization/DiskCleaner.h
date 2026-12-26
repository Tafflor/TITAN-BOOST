#pragma once
#include <QList>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <vector>

namespace titan {

struct CleanFile { QString path; quint64 size = 0; };
struct CleanCategory {
    QString id, name, description;
    QStringList roots;
    int minAgeHours = 24;
    bool recommended = true, recycleBin = false;
    QString drive;                  ///< z. B. "C:", eine Kategorie betrifft genau ein Laufwerk
    QStringList blockedBy;          ///< Laeuft eines dieser Programme, wird nichts geloescht
    // Ergebnis der Analyse
    std::vector<CleanFile> files;
    quint64 bytes = 0, fileCount = 0;
    QString note;
    bool blocked = false;
};
struct CleanResult { quint64 bytes = 0, files = 0, skipped = 0; };

/// Loescht nur Dateien, die vorher analysiert und angezeigt wurden.
class DiskCleaner {
public:
    static QList<CleanCategory> defaultCategories();
    /// Teilt Kategorien so auf, dass jede nur Ordner eines Laufwerks enthaelt.
    static QList<CleanCategory> splitByDrive(const QList<CleanCategory>& categories);
    static QList<CleanCategory> scan(QList<CleanCategory> categories, const std::atomic_bool& cancel);
    static CleanResult clean(const QList<CleanCategory>& scanned, const std::atomic_bool& cancel,
                             const std::function<void(int)>& progress = {});
    /// Schutzregel: nur bekannte Temp- und Cache-Ordner, nie Laufwerke, Profile oder persoenliche Ordner.
    static bool isSafeRoot(const QString& path);
};

} // namespace titan
