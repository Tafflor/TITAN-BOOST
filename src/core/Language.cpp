#include "titan/core/Language.h"
#include <QFile>
#include <QHash>
#include <atomic>

namespace titan {
namespace {
std::atomic_bool g_english = false;
QHash<QString, QString> load() {
    QHash<QString, QString> t;
    QFile f(":/resources/en.txt");
    if (!f.open(QIODevice::ReadOnly)) return t;
    const auto plain = [](QString s) { return s.replace("\\n", "\n"); };
    for (const auto& line : QString::fromUtf8(f.readAll()).remove('\r').split('\n'))
        if (const auto i = line.indexOf('|'); i > 0) t.insert(plain(line.left(i)), plain(line.mid(i + 1)));
    return t;
}
} // namespace
void setEnglish(bool on) { g_english = on; }
bool english() { return g_english; }
QString tx(const QString& german) {
    if (!g_english) return german;
    static const auto table = load();
    return table.value(german, german);
}
QString tx(const char* german) { return tx(QString::fromUtf8(german)); }
QLocale numberLocale() { return g_english ? QLocale(QLocale::English, QLocale::UnitedStates) : QLocale(QLocale::German); }
} // namespace titan
