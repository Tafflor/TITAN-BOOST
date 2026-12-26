#pragma once
#include <QLocale>
#include <QString>

namespace titan {
/// Texte stehen im Code auf Deutsch. tx() liefert sie in der gewaehlten Sprache, die Uebersetzungen stehen in resources/en.txt.
/// Fehlt eine Uebersetzung, bleibt der deutsche Text stehen. Darf aus jedem Thread aufgerufen werden.
QString tx(const char* german);
QString tx(const QString& german);
void setEnglish(bool on);
bool english();
/// Schreibweise von Zahlen passend zur Sprache.
QLocale numberLocale();
} // namespace titan
