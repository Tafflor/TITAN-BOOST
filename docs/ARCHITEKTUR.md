# Architektur

```
include/titan/<modul>/   Schnittstellen
src/<modul>/             Implementierung
  core/          Anwendung, Einstellungen, Datenbank, Sicherung, Protokoll
  platform/      Windows: WMI, PDH, Energieprofile, Prozesse, Registry
  monitoring/    Messwerte und FPS
  optimization/  Boost, Spiele, Reiniger, Autostart, Netzwerk, Speicherplatz
  benchmark/     Benchmark, Frametime-Statistik, Sitzungen
  ui/            Seiten und selbst gezeichnete Bedienelemente
tests/  resources/  assets/  installer/  scripts/  docs/
```

| Ziel | Inhalt | Hängt ab von |
|---|---|---|
| `titan_core` | Systemlogik, keine Widgets | Qt Core, Sql, Concurrent, Windows |
| `titan_ui` | Oberfläche | `titan_core`, Qt Widgets |
| `TitanBoost` | EXE | `titan_ui` |

`Application` besitzt alle Dienste. Die Seiten erhalten sie als Referenz und greifen nicht selbst auf Windows-Einstellungen zu.

## Änderungen und Sicherung

Jede umkehrbare Systemänderung läuft über `BackupManager::apply`:

1. alten Wert lesen
2. Datensatz als „offen“ in SQLite speichern
3. neuen Wert schreiben
4. Wert zurücklesen und Datensatz bestätigen

Scheitert Schritt 1 oder 2, wird nichts geändert. Beim Zurücksetzen wird der aktuelle Wert verglichen. Hat ein anderes Programm ihn inzwischen geändert, meldet TITAN BOOST einen Konflikt. Änderungen für die Spielzeit sind als temporär markiert und werden bei Spielende, beim Beenden und nach einem Absturz beim nächsten Start zurückgesetzt.

Der Registry-Handler akzeptiert nur Schlüssel auf einer festen Liste. Eine neue Optimierung braucht einen `ChangeHandler`, der lesen, schreiben und prüfen kann.

Ausnahme ist der Reiniger, denn Löschen ist nicht umkehrbar. Er löscht nur nach Bestätigung, nur Dateien aus der Analyse und folgt keinen Verknüpfungen.

## Threads

- Der Hauptthread zeichnet nur.
- `MonitorService` misst in einem eigenen Thread und sendet unveränderliche `SystemSnapshot`-Objekte.
- `FpsMonitor` liest ETW in einem eigenen Thread.
- Längere Aufgaben laufen über `runAsync` im Qt-Threadpool. Jeder Datenbankzugriff nutzt eine eigene Verbindung.

## Messquellen

| Wert | Quelle |
|---|---|
| CPU gesamt und je Thread | PDH, `% Processor Utility` |
| CPU je Prozess | `QueryProcessCycleTime`, weil Prozesszeiten bei aktivem Hyper-V zu niedrig ausfallen |
| GPU, VRAM | PDH, DXGI |
| GPU-Sensoren | NVML bei NVIDIA, sonst D3DKMT |
| FPS | ETW: DXGI und Direct3D 9 |

Fehlt ein Wert, bleibt er als `std::optional` leer und die Oberfläche zeigt „nicht verfügbar“.

## Updates

`Updater` lädt `update.json` und `update.json.sig` aus dem neuesten GitHub-Release und prüft die ECDSA-P-256-Signatur gegen `resources/update_key.inc`. Nur höhere Versionen werden angeboten. Das Setup startet erst nach Zustimmung und nur, wenn Größe und SHA-256 stimmen. Es wartet, bis TITAN BOOST beendet ist, und startet es danach neu.
