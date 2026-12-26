#pragma once
#include <QList>
#include <QStringList>
#include <QVariantMap>

namespace titan::win {
/// Synchron, nur aus Hintergrundthreads aufrufen.
QList<QVariantMap> wmiQuery(const QString& nameSpace, const QString& wql, const QStringList& fields);
}
