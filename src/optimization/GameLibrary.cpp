#include "titan/core/Language.h"
#include "titan/optimization/GameLibrary.h"
#include "titan/platform/WinUtil.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <appmodel.h>

namespace titan {
namespace {
QString normal(const QString& p) { return QDir::cleanPath(QDir::fromNativeSeparators(p)); }
QString readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void addSteam(QList<Game>& out) {
    // Laufzeitpakete und Dauerprogramme sind keine Spiele.
    static const QSet<QString> skip{"228980", "250820", "431960", "1070560", "1391110", "1628350", "365670"};
    QSet<QString> seen;
    for (const auto& lib : GameLibrary::steamLibraries()) {
        QDir dir(lib + "/steamapps");
        for (const auto& file : dir.entryList({"appmanifest_*.acf"}, QDir::Files)) {
            QString id, name, sub;
            for (const auto& [k, v] : GameLibrary::parseVdf(readAll(dir.filePath(file)))) {
                if (k == "appid" && id.isEmpty()) id = v;
                else if (k == "name" && name.isEmpty()) name = v;
                else if (k == "installdir" && sub.isEmpty()) sub = v;
            }
            const QString path = normal(dir.filePath("common/" + sub));
            if (id.isEmpty() || sub.isEmpty() || skip.contains(id) || seen.contains(id) || !QDir(path).exists()) continue;
            seen << id;
            out << Game{"steam:" + id, name, "Steam", path, {}};
        }
    }
}
void addGog(QList<Game>& out) {
    const QString base = "SOFTWARE\\GOG.com\\Games";
    for (const auto& id : win::regSubKeys(HKEY_LOCAL_MACHINE, base, KEY_WOW64_32KEY)) {
        const auto get = [&](const char* n) { return win::regString(HKEY_LOCAL_MACHINE, base + "\\" + id, n, KEY_WOW64_32KEY).value_or(QString()); };
        const QString path = normal(get("path"));
        if (!get("dependsOn").isEmpty() || get("path").isEmpty() || !QDir(path).exists()) continue;
        out << Game{"gog:" + id, get("gameName"), "GOG", path, normal(get("exe"))};
    }
}
void addUbisoft(QList<Game>& out) {
    const QString base = "SOFTWARE\\Ubisoft\\Launcher\\Installs";
    for (const auto& id : win::regSubKeys(HKEY_LOCAL_MACHINE, base, KEY_WOW64_32KEY)) {
        const auto raw = win::regString(HKEY_LOCAL_MACHINE, base + "\\" + id, "InstallDir", KEY_WOW64_32KEY);
        if (!raw || raw->isEmpty() || !QDir(*raw).exists()) continue;
        const QString path = normal(*raw);
        out << Game{"ubisoft:" + id, QFileInfo(path).fileName(), "Ubisoft", path, {}};
    }
}
const QString kRobloxId = "roblox", kRobloxExe = "RobloxPlayerBeta.exe";
/// Installationsordner der Roblox-App aus dem Microsoft Store.
QString robloxStoreDir() {
    UINT32 count = 0, length = 0;
    const wchar_t* family = L"ROBLOXCorporation.RobloxGDK_55nm5eh3cm0pr";
    if (GetPackagesByPackageFamily(family, &count, nullptr, &length, nullptr) != ERROR_INSUFFICIENT_BUFFER || !count) return {};
    std::vector<PWSTR> names(count);
    std::vector<wchar_t> buffer(length);
    if (GetPackagesByPackageFamily(family, &count, names.data(), &length, buffer.data()) != ERROR_SUCCESS || !count) return {};
    wchar_t path[1024];
    UINT32 n = UINT32(std::size(path));
    return GetPackagePathByFullName(names[0], &n, path) == ERROR_SUCCESS ? normal(QString::fromWCharArray(path)) : QString();
}
void addRoblox(QList<Game>& out) {
    QString dir = GameLibrary::robloxDir(win::expandEnv("%LOCALAPPDATA%"));
    if (dir.isEmpty()) dir = robloxStoreDir();
    if (!dir.isEmpty()) out << Game{kRobloxId, "Roblox", "Roblox", dir, {}};
}
} // namespace

QString GameLibrary::robloxDir(const QString& local) {
    // Der Versionsordner wechselt mit jedem Roblox-Update, deshalb zaehlt der Ordner darueber.
    for (const char* name : {"Roblox", "Bloxstrap", "Fishstrap"}) {
        const QString root = normal(local + "/" + name);
        const QDir versions(root + "/Versions");
        for (const auto& v : versions.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (QFileInfo(versions.filePath(v) + "/" + kRobloxExe).isFile()) return root;
    }
    return {};
}

QList<QPair<QString, QString>> GameLibrary::parseVdf(const QString& text) {
    static const QRegularExpression re(R"re("((?:[^"\\]|\\.)*)"[ \t]+"((?:[^"\\]|\\.)*)")re");
    QList<QPair<QString, QString>> out;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        out << qMakePair(m.captured(1).toLower(), m.captured(2).replace("\\\\", "\\").replace("\\\"", "\""));
    }
    return out;
}

bool GameLibrary::isHelperExe(const QString& exe) {
    const QString n = exe.toLower();
    if (win::isAntiCheat(n)) return true;
    static const char* parts[] = {"launcher", "crash", "helper", "redist", "setup", "install", "webview", "cefprocess", "overlay",
                                  "anticheat", "battleye", "report", "updater", "subprocess", "benchmarktool"};
    for (const char* p : parts) if (n.contains(p)) return true;
    return false;
}

std::optional<win::ProcessInfo> GameLibrary::findProcess(const Game& g, const QList<win::ProcessInfo>& procs) {
    const QString prefix = normal(g.directory).toLower() + "/", exe = normal(g.executable).toLower();
    std::optional<win::ProcessInfo> best;
    for (const auto& p : procs) {
        if (g.id == kRobloxId) {
            // Ueber den Namen, das gilt fuer jede Version und Quelle. Roblox bleibt nach dem Schliessen
            // im Infobereich aktiv, deshalb zaehlt nur ein Prozess mit sichtbarem Fenster.
            if (p.hasWindow && !p.name.compare(kRobloxExe, Qt::CaseInsensitive) && (!best || p.workingSet > best->workingSet)) best = p;
            continue;
        }
        if (p.path.isEmpty()) continue;
        const QString path = normal(p.path).toLower();
        const bool exact = !g.executable.isEmpty() && path == exe;
        // Manuelle Spiele nur ueber ihre EXE erkennen, der Ordner koennte beliebige Programme enthalten.
        if (g.launcher == "Manuell" ? !exact : (!path.startsWith(prefix) || isHelperExe(p.name))) continue;
        if (!best || p.workingSet > best->workingSet) best = p;
    }
    return best;
}

QList<Game> GameLibrary::epicGames(const QString& manifestDir, const QString& launcherData) {
    QList<Game> out;
    QSet<QString> seen;
    const auto add = [&](const QString& id, const QString& name, const QString& dir, const QString& exe) {
        const QString path = normal(dir), full = normal(path + "/" + exe);
        // Zusatzinhalte haben keine EXE. Bei deinstallierten Spielen fehlt die Datei.
        if (dir.isEmpty() || exe.isEmpty() || seen.contains(path.toLower()) || !QFileInfo(full).isFile()) return;
        seen << path.toLower();
        out << Game{"epic:" + id, name.isEmpty() ? QFileInfo(path).fileName() : name, "Epic Games", path, full};
    };

    // Neuer Launcher: Verlauf mit einer JSON-Zeile je Aenderung, die letzte Zeile je Installation gilt.
    QMap<QString, QJsonObject> installs;
    for (const auto& line : readAll(launcherData + "/installations.jsonl").split('\n', Qt::SkipEmptyParts)) {
        const auto o = QJsonDocument::fromJson(line.toUtf8()).object();
        if (const QString id = o["installationId"].toString(); !id.isEmpty()) installs[id] = o;
    }
    const auto catalog = QJsonDocument::fromJson(readAll(launcherData + "/cache/prod/catalog-cache.json").toUtf8()).object()["items"].toObject();
    for (auto it = installs.cbegin(); it != installs.cend(); ++it) {
        const auto& o = it.value();
        if (o["namespace"].toString() == "ue" || !o["parentInstallationId"].toString().isEmpty()) continue;   // Unreal Engine und Zusatzinhalte
        QString name = catalog[o["itemId"].toString()].toObject()["item"].toObject()["title"].toString();
        if (name.isEmpty())   // aus dem alten Launcher uebernommene Spiele
            name = QJsonDocument::fromJson(readAll(launcherData + "/import-scan/v1-items/" + it.key() + ".item").toUtf8()).object()["DisplayName"].toString();
        add(o["artifactId"].toString(), name, o["dir"].toString(), o["launchExecutable"].toString());
    }

    // Alter Launcher: eine Datei je Spiel.
    const QDir dir(manifestDir);
    for (const auto& f : manifestDir.isEmpty() ? QStringList() : dir.entryList({"*.item"}, QDir::Files)) {
        const auto o = QJsonDocument::fromJson(readAll(dir.filePath(f)).toUtf8()).object();
        if (o["CatalogNamespace"].toString() == "ue") continue;
        add(o["AppName"].toString(), o["DisplayName"].toString(), o["InstallLocation"].toString(), o["LaunchExecutable"].toString());
    }
    return out;
}

bool GameLibrary::matches(const Game& g, const QString& query) {
    // Ohne Akzente, Leer- und Sonderzeichen: "rocketleague" findet "Rocket League®".
    const auto plain = [](const QString& s) {
        QString r;
        for (const QChar c : s.normalized(QString::NormalizationForm_D)) if (c.isLetterOrNumber()) r += c.toCaseFolded();
        return r;
    };
    const QString text = plain(g.name) + ' ' + plain(g.launcher);
    for (const auto& word : query.split(' ', Qt::SkipEmptyParts))
        if (!text.contains(plain(word))) return false;
    return true;
}

QStringList GameLibrary::steamLibraries() {
    const auto root = win::regString(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath");
    if (!root) return {};
    QStringList libs{normal(*root)};
    for (const auto& [k, v] : parseVdf(readAll(*root + "/steamapps/libraryfolders.vdf")))
        if (k == "path" && !libs.contains(normal(v), Qt::CaseInsensitive)) libs << normal(v);
    return libs;
}

QList<Game> GameLibrary::detect() const {
    QList<Game> out;
    if (searchInstalled) {
        addSteam(out);
        const QString epic = win::regString(HKEY_CURRENT_USER, "Software\\Epic Games\\EpicGamesLauncher", "AppDataPath").value_or(QString());
        out << epicGames(win::expandEnv("%ProgramData%") + "/Epic/EpicGamesLauncher/Data/Manifests",
                         QFileInfo::exists(epic + "/installations.jsonl") ? epic : win::expandEnv("%LOCALAPPDATA%") + "/com.epicgames.eglv2");
        addGog(out);
        addUbisoft(out);
        addRoblox(out);
    }
    for (const auto& r : m_db.query("SELECT * FROM games")) {
        const QString exe = normal(r["exe"].toString());
        out << Game{r["id"].toString(), r["name"].toString(), "Manuell", QFileInfo(exe).path(), exe};
    }
    std::sort(out.begin(), out.end(), [](const Game& a, const Game& b) { return a.name.localeAwareCompare(b.name) < 0; });
    return out;
}

Result GameLibrary::addManual(const QString& name, const QString& exe) {
    const QFileInfo f(exe);
    if (!f.isFile() || f.suffix().compare("exe", Qt::CaseInsensitive) != 0) return Result::fail(tx("Bitte eine vorhandene EXE-Datei wählen."));
    if (!win::protectionReason(f.fileName(), f.absoluteFilePath(), win::windowsDir()).isEmpty())
        return Result::fail(tx("Windows- und Sicherheitsprogramme lassen sich nicht als Spiel hinzufügen."), Result::Code::NotAllowed);
    const QString path = normal(f.absoluteFilePath());
    if (!m_db.query("SELECT id FROM games WHERE exe=? COLLATE NOCASE", {path}).isEmpty()) return Result::fail(tx("Dieses Spiel ist schon eingetragen."));
    return m_db.exec("INSERT INTO games(id,name,exe) VALUES(?,?,?)", {"manual:" + QUuid::createUuid().toString(QUuid::WithoutBraces),
                     name.trimmed().isEmpty() ? f.completeBaseName() : name.trimmed(), path})
        ? Result::success() : Result::fail(tx("Speichern fehlgeschlagen."));
}
void GameLibrary::removeManual(const QString& id) { m_db.exec("DELETE FROM games WHERE id=?", {id}); }
} // namespace titan
