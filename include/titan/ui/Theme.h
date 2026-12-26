#pragma once
#include <QColor>
#include <QFont>
#include <QString>

class QApplication;

namespace titan::ui {
namespace color {
// Werte des dunklen Designs, applyTheme() setzt die des hellen.
inline QColor bg{0x10, 0x12, 0x17}, sidebar{0x14, 0x16, 0x1d}, panel{0x17, 0x1a, 0x21}, raised{0x1f, 0x23, 0x2d}, border{0x2a, 0x2f, 0x3b};
inline QColor text{0xef, 0xf1, 0xf6}, muted{0x9a, 0xa3, 0xb5};
inline QColor faint, accentOff, accentText, navActive, nav, knob, track, busy;
// Diagrammfarben folgen der Groesse, geprueft auf Kontrast und Farbfehlsichtigkeit.
inline QColor cpu{0x39, 0x87, 0xe5}, gpu{0x19, 0x9e, 0x70}, ram{0x9b, 0x6b, 0xff}, fps{0xc9, 0x85, 0x00};
// Statusfarben, nie als Datenreihe und immer mit Symbol oder Text.
inline QColor good{0x3c, 0xc4, 0x7c}, warning{0xf2, 0xb1, 0x3c}, critical{0xf0, 0x6a, 0x6a};
}
/// Symbole aus der mit Windows 10 und 11 gelieferten Schrift "Segoe MDL2 Assets".
namespace glyph {
inline constexpr char16_t dashboard = 0xE80F, boost = 0xE945, gaming = 0xE7FC, cpu = 0xE950, ram = 0xE964, gpu = 0xE7F4, windows = 0xE713,
    storage = 0xEDA2, cleaner = 0xE74D, startup = 0xE7E8, network = 0xE968, monitor = 0xE9D9, reports = 0xE9F9, benchmark = 0xEC4A, restore = 0xE777, settings = 0xE90F,
    ok = 0xE73E, warn = 0xE7BA, info = 0xE946, tip = 0xEA80, shield = 0xE83D;
}
QFont iconFont(int px);
void applyTheme(QApplication& app, bool light = false);
bool lightTheme();
} // namespace titan::ui
