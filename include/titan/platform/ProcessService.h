#pragma once
#include "titan/core/Result.h"
#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>

namespace titan::win {

struct ProcessInfo {
    quint32 pid = 0, parentPid = 0;
    quint64 created = 0;          ///< FILETIME, unterscheidet wiederverwendete PIDs
    QString name, path, description, company;
    double cpuPercent = 0;        ///< Anteil an der Gesamtleistung aller Kerne
    quint64 workingSet = 0, privateBytes = 0;
    bool hasWindow = false;
    bool isProtected = false;     ///< System-, Sicherheits- oder Anti-Cheat-Prozess, wird nie angefasst
    QString protectReason;
};

/// CPU-Werte entstehen aus der Differenz zweier Aufrufe von sample().
class ProcessSampler {
public:
    QList<ProcessInfo> sample();
private:
    struct Prev { quint64 created, cycles, tsc; };
    struct Meta { quint64 created; QString path, description, company, reason; bool guarded; };
    QHash<quint32, Prev> m_prev;
    QHash<quint32, Meta> m_meta;
    QMutex m_mutex;
};

/// Reine Namens- und Pfadregel, ohne Systemzugriff testbar. Leerer Text = nicht geschuetzt.
QString protectionReason(const QString& exeName, const QString& path, const QString& windowsDir);
bool isAntiCheat(const QString& exeName);
/// Spiele, deren Anti-Cheat im Spielprozess selbst steckt. Ihre Prioritaet bleibt unangetastet.
bool hasOwnAntiCheat(const QString& exeName);
quint64 processCreationTime(quint32 pid);
quint32 foregroundPid();
/// Schickt den Fenstern WM_CLOSE. Das Programm darf nachfragen oder ablehnen.
Result requestClose(quint32 pid, quint64 created);

} // namespace titan::win
