# Bauen

## Voraussetzungen

| Komponente | Version | Hinweis |
|---|---|---|
| Visual Studio 2022 | 17.x | Workload „Desktopentwicklung mit C++“, enthält CMake, Ninja und Windows SDK |
| Qt | 6.8.3, `msvc2022_64` | nur Qt Base, erwartet in `C:\Qt\6.8.3\msvc2022_64` |
| Inno Setup | 6.x | nur für das Setup |

SQLite steckt im Qt-Plugin `qsqlite`. PDH, DXGI, WMI und ETW gehören zu Windows. NVML wird nur geladen, wenn der NVIDIA-Treiber es mitbringt.

Liegt Qt an einem anderen Ort, vorher `QT_DIR` setzen:

```powershell
$env:QT_DIR = "D:\Qt\6.8.3\msvc2022_64"
```

## Befehle

Alle Befehle im Projektordner ausführen.

Release bauen, Ergebnis in `build\release\bin`:

```powershell
.\scripts\build.cmd
```

Tests ausführen, rund 40 Sekunden:

```powershell
.\scripts\test.cmd
```

Programmverzeichnis `dist` und Setup in `build\installer` erzeugen:

```powershell
.\scripts\package.cmd
```

`dist` läuft ohne installiertes Qt. Die EXE in `build\release\bin` braucht dagegen `C:\Qt\6.8.3\msvc2022_64\bin` im `PATH`.

Mit Visual Studio: Ordner öffnen, Voreinstellung `release` oder `debug` wählen, Startelement `TitanBoost.exe`.

## Version und Icon

Die Version steht in `CMakeLists.txt` bei `project(... VERSION ...)` und gilt für EXE und Setup. `python scripts\make_icon.py` erzeugt das Icon neu und braucht Pillow.

## Setup

- Installiert ohne Administratorrechte für den aktuellen Benutzer. Der Dialog bietet auch „für alle Benutzer“ an.
- Still: `/VERYSILENT /CURRENTUSER`, Deinstallation mit `unins000.exe /VERYSILENT`.
- Setup und EXE sind nicht signiert. Windows SmartScreen warnt deshalb vor heruntergeladenen Kopien. Für eine Veröffentlichung ist ein Codesignatur-Zertifikat nötig.

## Tests

| Test | Prüft |
|---|---|
| logic | Frametime-Statistik, Schutz- und Registry-Listen, Spielzuordnung, Netzwerkdiagnose |
| backup | Sichern, Anwenden, Zurücksetzen, Konflikte, Absturzfall |
| cleaner | Löschregeln, Altersgrenze und Verknüpfungen, nur in eigenen Testordnern |
| storage | Ordnergrößen, Schutzregeln, Verschieben und Papierkorb mit eigenen Testdateien |
| system | Messwerte dieses PCs, Eigenverbrauch der Überwachung |
| gaming | Spielstart, Boost, Aufzeichnung und Rücksetzung mit Testprozessen |
| fps | ETW-Messung gegen ein eigenes Direct3D-Fenster |
| benchmark | Messungen und Vergleich |

`system`, `fps` und `gaming` brauchen einen angemeldeten Desktop. `ui_snapshot <Ordner> <Breite> <Höhe> [Seite ...]` rendert die Seiten als PNG.

## Update veröffentlichen

Einmalig: öffentliches GitHub-Projekt anlegen und `Name/Projekt` in `installer/update-repo.txt` eintragen. Ist die Datei leer, sind Updates im Build abgeschaltet.

Für jede neue Version:

1. Version in `CMakeLists.txt` erhöhen und die Neuheiten oben in `resources/changelog.txt` eintragen. Das Fenster „Was ist neu“ und der Update-Hinweis zeigen sie an, ohne Eintrag wird nichts signiert.
2. `scripts\package.cmd` ausführen. Die drei Dateien liegen danach in `build\update`.
3. Auf GitHub ein Release mit dem Tag `v<Version>` (zum Beispiel `v1.4.0`) anlegen, alle drei Dateien anhängen und veröffentlichen.

`keys\update.key` signiert die Updates und gehört niemals ins Internet. Windows verschlüsselt die Datei für das Konto, das sie erzeugt hat. Geht sie oder das Konto verloren, nehmen verteilte Versionen keine Updates mehr an und müssen einmal von Hand neu installiert werden.
