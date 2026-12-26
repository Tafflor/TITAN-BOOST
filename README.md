# TITAN BOOST

PC- und Gaming-Optimierer für Windows 10 (ab 1809) und Windows 11, x64. C++20, Qt 6 Widgets, MSVC 2022.

- [Architektur](docs/ARCHITEKTUR.md)
- [Bauen, testen, Setup erzeugen](docs/BUILD.md)

## Module

| Seite | Funktion |
|---|---|
| Dashboard | Live-Werte und Verläufe von CPU, GPU, RAM, Datenträgern und Netzwerk |
| PC-Boost | Analyse mit Bericht. Geändert wird nur die bestätigte Auswahl |
| Gaming Booster | Spieleerkennung (Steam, Epic mit altem und neuem Launcher, GOG, Ubisoft, manuell), Suche in der Spieleliste, Optimierungen nur für die Spielzeit |
| FPS-Monitor | FPS, 1-%-Low, Frametimes, Sitzungen aufzeichnen und vergleichen |
| CPU, RAM, GPU | Auslastung, Takt, verfügbare Sensoren, Prozesse |
| Windows | Energieprofil, Spielmodus |
| Speicher | Ordnerbaum mit Größen, größte Dateien, Dateitypen. Einträge zeigen, verschieben oder in den Papierkorb legen |
| Reiniger | Räumt jede SSD und HDD einzeln oder zusammen auf: temporäre Dateien, Browser- und Shader-Caches, Papierkorb. Dateiliste vor dem Löschen |
| Autostart | Einträge ein- und ausschalten, nie löschen |
| Netzwerk | Latenz, Schwankung, Paketverlust, DNS-Antwortzeit, Diagnose |
| Benchmark | Vorher-Nachher-Vergleich mit Messstreuung |
| Wiederherstellung | Jede Änderung mit altem und neuem Wert, einzeln oder komplett zurücksetzbar |

## Bewusste Grenzen

- **FPS:** Die Messung nutzt Windows-Ereignisse (ETW) von DXGI und Direct3D 9. Spiele mit Vulkan oder OpenGL liefern meist keine Werte. Nötig sind Administratorrechte oder die Mitgliedschaft in der Gruppe „Leistungsprotokollbenutzer“.
- **CPU-Temperatur:** Sie erscheint nur, wenn das Mainboard sie Windows bereitstellt. Sonst wäre ein Kernel-Treiber nötig, den Anti-Cheat-Systeme blockieren können.
- **Löschen ist endgültig:** Deshalb löscht der Boost nie, sondern nur der Reiniger nach Bestätigung.
- **RAM:** Es gibt keine künstliche Speicherfreigabe. Das Programm zeigt große Verbraucher und schließt sie auf Wunsch regulär.
- **Übertaktung, Spannung, BIOS, TCP-Registry, DNS:** wird nicht verändert.
- **Sicherheits- und Anti-Cheat-Programme** lassen sich im Autostart nicht abschalten. Läuft ein Anti-Cheat, entfällt die Prioritätserhöhung des Spiels.
- **Startzeit im Benchmark:** nur mit Administratorrechten lesbar.

## Daten

Datenbank, Einstellungen und Protokolle liegen in `%LOCALAPPDATA%\TitanBoost`. Die Deinstallation lässt diesen Ordner stehen, damit Sicherungen erhalten bleiben. Er kann danach von Hand gelöscht werden.

## Lizenzen

Qt wird dynamisch unter der LGPL v3 genutzt. Hinweise und Lizenztexte liegen in [installer/licenses](installer/licenses/THIRD_PARTY.txt) und im Programmordner.
