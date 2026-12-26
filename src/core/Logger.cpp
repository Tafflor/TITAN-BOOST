#include "titan/core/Logger.h"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>

namespace titan::Log {
namespace {
constexpr qint64 kMaxBytes = 2 * 1024 * 1024;
constexpr int kKeep = 3;
QMutex g_mutex;
QFile g_file;
QString g_path;

void rotate() {
    g_file.close();
    QFile::remove(g_path + "." + QString::number(kKeep));
    for (int i = kKeep - 1; i >= 1; --i)
        QFile::rename(g_path + "." + QString::number(i), g_path + "." + QString::number(i + 1));
    QFile::rename(g_path, g_path + ".1");
    if (!g_file.open(QIODevice::Append)) return;
}

void write(const char* level, const char* module, const QString& message) {
    QMutexLocker lock(&g_mutex);
    if (!g_file.isOpen()) return;
    const QString line = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz") + " [" + level + "] "
        + module + ": " + message + "\n";
    g_file.write(line.toUtf8());
    g_file.flush();
    if (g_file.size() > kMaxBytes) rotate();
}

void qtHandler(QtMsgType type, const QMessageLogContext&, const QString& msg) {
    switch (type) {
    case QtDebugMsg: return;
    case QtInfoMsg: write("INFO", "qt", msg); break;
    case QtWarningMsg: write("WARN", "qt", msg); break;
    case QtCriticalMsg:
    case QtFatalMsg: write("ERROR", "qt", msg); break;
    }
}
} // namespace

void init(const QString& directory) {
    {
        QMutexLocker lock(&g_mutex);
        QDir().mkpath(directory);
        g_path = directory + "/titanboost.log";
        g_file.setFileName(g_path);
        if (!g_file.open(QIODevice::Append)) return;
    }
    qInstallMessageHandler(qtHandler);
}
void shutdown() {
    qInstallMessageHandler(nullptr);
    QMutexLocker lock(&g_mutex);
    g_file.close();
}
QString filePath() { return g_path; }
void info(const char* m, const QString& s) { write("INFO", m, s); }
void warn(const char* m, const QString& s) { write("WARN", m, s); }
void error(const char* m, const QString& s) { write("ERROR", m, s); }
} // namespace titan::Log
