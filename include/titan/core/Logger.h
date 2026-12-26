#pragma once
#include <QString>

namespace titan::Log {
/// Leitet Qt-Meldungen und eigene Eintraege in eine rotierende Logdatei um.
void init(const QString& directory);
void shutdown();
QString filePath();
void info(const char* module, const QString& message);
void warn(const char* module, const QString& message);
void error(const char* module, const QString& message);
} // namespace titan::Log
