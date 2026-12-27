#pragma once
#include "titan/core/Database.h"
#include "titan/core/Result.h"
#include "titan/platform/ProcessService.h"
#include <QHash>
#include <QList>
#include <optional>

namespace titan {

struct Game { QString id, name, launcher, directory, executable; };

class GameLibrary {
public:
    static QStringList steamLibraries();
    /// Liest die Installationslisten des alten (Manifeste) und des neuen Epic Launchers.
    static QList<Game> epicGames(const QString& manifestDir, const QString& launcherData);
    /// Ordner der Roblox-Installation unter %LOCALAPPDATA%, auch ueber Bloxstrap oder Fishstrap. Leer, wenn nur Studio oder nichts da ist.
    static QString robloxDir(const QString& localAppData);
    /// Suche nach Name oder Quelle, ohne Ruecksicht auf Schreibweise und Leerzeichen.
    static bool matches(const Game& g, const QString& query);
    explicit GameLibrary(Database& db) : m_db(db) {}
    QList<Game> detect() const;   ///< Steam, Epic, GOG, Ubisoft, Roblox und manuell hinzugefuegte Spiele
    bool searchInstalled = true;  ///< Tests schalten das ab und sehen nur manuelle Spiele
    Result addManual(const QString& name, const QString& exe);
    void removeManual(const QString& id);

    /// Liest die Schluessel/Wert-Paare einer Valve-VDF-Datei, verschachtelte Ebenen flach.
    static QList<QPair<QString, QString>> parseVdf(const QString& text);
    /// Hauptprozess des Spiels unter den laufenden Prozessen.
    static std::optional<win::ProcessInfo> findProcess(const Game& g, const QList<win::ProcessInfo>& procs);
    static bool isHelperExe(const QString& exeName);
private:
    Database& m_db;
};

} // namespace titan
