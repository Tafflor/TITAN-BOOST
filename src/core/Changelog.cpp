#include "titan/core/Changelog.h"
#include <QVersionNumber>

namespace titan {
QList<ReleaseNotes> parseChangelog(const QString& text) {
    QList<ReleaseNotes> all;
    for (const auto& raw : text.split('\n')) {
        const QString l = raw.trimmed();
        if (l.startsWith("# ")) all.append({l.mid(2).trimmed(), {}});
        else if (l.startsWith("- ") && !all.isEmpty()) all.last().items << l.mid(2).trimmed();
    }
    return all;
}
bool isNewSince(const QString& version, const QString& lastSeen, const QString& current) {
    if (lastSeen.isEmpty()) return version == current;
    return QVersionNumber::fromString(version) > QVersionNumber::fromString(lastSeen);
}
} // namespace titan
