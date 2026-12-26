#pragma once
#include <QList>
#include <QString>
#include <QStringList>

namespace titan {

struct ReleaseNotes { QString version; QStringList items; };

/// Liest resources/changelog.txt: "# Version", darunter "- Titel: Beschreibung". Neueste Version zuerst.
QList<ReleaseNotes> parseChangelog(const QString& text);
/// Ist version neuer als lastSeen? Ohne lastSeen gilt nur die aktuelle Version als neu.
bool isNewSince(const QString& version, const QString& lastSeen, const QString& current);

} // namespace titan
