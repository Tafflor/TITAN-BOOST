#include "titan/core/Language.h"
#include "titan/optimization/FpsAdvisor.h"
#include "titan/monitoring/SystemInfo.h"
#include "titan/platform/WinUtil.h"
#include "titan/platform/Wmi.h"
#include <QRegularExpression>
#include <QSet>
#include <cmath>

namespace titan {
namespace fpsadvice {
std::optional<int> ratedRamSpeed(const QString& part) {
    static const QSet<int> known{2400, 2666, 2800, 2933, 3000, 3200, 3333, 3466, 3600, 3733, 3800, 4000, 4133, 4266, 4400, 4600, 4800,
                                 5200, 5600, 6000, 6200, 6400, 6600, 6800, 7000, 7200, 7600, 7800, 8000, 8200, 8400};
    static const QRegularExpression four("(?<!\\d)(\\d{4})(?=C\\d|J\\d|$)");
    for (auto it = four.globalMatch(part.trimmed().toUpper()); it.hasNext();)
        if (const int v = it.next().captured(1).toInt(); known.contains(v)) return v;
    return std::nullopt;
}

Hardware readHardware() {
    Hardware h;
    for (const auto& r : win::wmiQuery("ROOT\\CIMV2", "SELECT PartNumber,ConfiguredClockSpeed FROM Win32_PhysicalMemory", {"PartNumber", "ConfiguredClockSpeed"})) {
        h.ramParts << r["PartNumber"].toString();
        const int v = r["ConfiguredClockSpeed"].toInt();
        if (v > 0) h.ramSpeed = h.ramSpeed ? std::min(h.ramSpeed, v) : v;
    }
    DEVMODEW cur{}, m{};
    cur.dmSize = m.dmSize = sizeof(DEVMODEW);
    if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &cur)) {
        h.hz = int(cur.dmDisplayFrequency);
        for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &m); ++i)
            if (m.dmPelsWidth == cur.dmPelsWidth && m.dmPelsHeight == cur.dmPelsHeight) h.maxHz = std::max(h.maxHz, int(m.dmDisplayFrequency));
    }
    h.recording = win::regDword(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\GameDVR", "HistoricalCaptureEnabled").value_or(0) != 0;
    return h;
}

QList<Item> fromHardware(const Hardware& h) {
    QList<Item> l;
    int rated = 0;
    for (const auto& p : h.ramParts) {
        const auto v = ratedRamSpeed(p);
        if (!v) { rated = 0; break; }
        rated = rated ? std::min(rated, *v) : *v;   // der langsamste Riegel bestimmt
    }
    if (rated && h.ramSpeed) {
        if (h.ramSpeed < rated * 0.93)
            l << Item{QString(tx("Dein RAM läuft mit %1 statt %2 MT/s")).arg(h.ramSpeed).arg(rated),
                      tx("Das kostet in vielen Spielen spürbar FPS. Schalte im BIOS das Speicherprofil XMP, DOCP oder EXPO ein. TITAN BOOST ändert das BIOS nicht. "
                      "Startet der PC danach nicht stabil, stelle das Profil wieder aus."), true, {}};
        else l << Item{QString(tx("RAM läuft mit vollem Takt (%1 MT/s)")).arg(h.ramSpeed), {}, false, {}};
    }
    if (h.hz > 1 && h.maxHz > h.hz + 5)
        l << Item{QString(tx("Dein Monitor läuft mit %1 statt %2 Hz")).arg(h.hz).arg(h.maxHz), tx("Mehr Bilder kann er erst zeigen, wenn du die Bildwiederholrate in Windows erhöhst."), true, "ms-settings:display-advanced"};
    else if (h.hz > 1) l << Item{QString(tx("Monitor läuft mit seiner höchsten Bildrate (%1 Hz)")).arg(h.hz), {}, false, {}};
    if (h.recording) l << Item{tx("Windows nimmt im Hintergrund dein Spiel auf"), tx("Die Aufnahme kostet Leistung. Schalte sie aus, wenn du sie nicht brauchst."), true, "ms-settings:gaming-gamedvr"};
    else l << Item{tx("Keine Hintergrundaufnahme durch Windows"), {}, false, {}};
    return l;
}

std::optional<Item> fromGame(double fps, std::optional<double> gpu, std::optional<double> cpu, int hz) {
    if (fps < 5 || !gpu) return std::nullopt;
    const QString now = QString("%1 FPS, GPU %2 %").arg(formatNumber(fps, 0), formatNumber(*gpu, 0));
    if (*gpu >= 93) return Item{tx("Die Grafikkarte ist ausgelastet (") + now + ")", tx("Mehr FPS bringen niedrigere Grafikdetails, eine kleinere Auflösung oder DLSS/FSR im Spiel."), true, {}};
    if (*gpu >= 80) return std::nullopt;
    QList<int> caps{30, 60, 120, 144, 165, 240, 250, 300, 360};
    if (hz > 1) caps << hz;
    for (int c : caps)
        if (std::abs(fps - c) <= std::max(1.0, c * 0.015))
            return Item{QString(tx("Vermutlich begrenzt ein FPS-Limit bei etwa %1 (%2)")).arg(c).arg(now),
                        tx("Die Grafikkarte hat noch Luft. Erhöhe im Spiel die maximalen FPS und schalte VSync aus. Prüfe auch ein Limit im Grafiktreiber."), true, {}};
    return Item{tx("Prozessor, RAM oder ein FPS-Limit bremst (") + now + (cpu ? ", CPU " + formatNumber(*cpu, 0) + " %" : QString()) + ")",
                tx("Die Grafikkarte hat noch Luft. Hier helfen der Boost, voller RAM-Takt und weniger Programme im Hintergrund."), true, {}};
}
} // namespace fpsadvice

void BoostMeter::start() {
    if (m_state == Running) return;
    m_before = m_boosted();
    m_phase = 0;
    m_ms = 0;
    m_wait = kEnterMs;
    m_result = {};
    for (auto& f : m_frames) f.clear();
    m_state = Running;
    m_set(withBoost(0));
    emit changed();
}

void BoostMeter::cancel(const QString& reason) {
    if (m_state != Running) return;
    m_state = Aborted;
    m_reason = reason;
    m_set(m_before);
    emit changed();
}

int BoostMeter::percentDone() const { return int(100 * (m_phase + std::min(1.0, m_ms / (kSettleMs + kPhaseMs))) / kPhases); }

void BoostMeter::add(const std::vector<float>& frames, bool foreground) {
    if (m_state != Running) return;
    if (!foreground) m_wait = kEnterMs;   // nach der Rueckkehr laedt das Spiel oft nach und ruckelt
    const bool want = withBoost(m_phase);
    if (m_boosted() != want) { m_set(want); return; }
    if (!foreground) return;   // im Hintergrund drosseln viele Spiele ihre FPS
    for (float f : frames) {
        if (!(f > 0)) continue;
        if (m_wait > 0) { m_wait -= f; continue; }
        m_ms += f;
        if (m_ms > kSettleMs) m_frames[m_phase].push_back(f);
    }
    if (m_ms >= kSettleMs + kPhaseMs) {
        m_ms = 0;
        if (++m_phase == kPhases) {
            std::vector<float> off, on;
            double gain[kPairs], mean = 0, var = 0;
            for (int p = 0; p < kPhases; ++p) {
                auto& all = withBoost(p) ? on : off;
                all.insert(all.end(), m_frames[p].begin(), m_frames[p].end());
            }
            for (int i = 0; i < kPairs; ++i) {
                const double a = computeFrameStats(m_frames[2 * i]).avgFps, b = computeFrameStats(m_frames[2 * i + 1]).avgFps;
                gain[i] = (withBoost(2 * i) ? a / b : b / a) * 100 - 100;
                mean += gain[i] / kPairs;
            }
            for (const double g : gain) var += (g - mean) * (g - mean) / (kPairs - 1);
            m_result.off = computeFrameStats(std::move(off));
            m_result.on = computeFrameStats(std::move(on));
            m_result.percent = m_result.on.avgFps / m_result.off.avgFps * 100 - 100;
            // 95-%-Bereich des mittleren Gewinns (t-Verteilung, 5 Freiheitsgrade). Eindeutig nur, wenn er die Null nicht enthaelt.
            static_assert(kPairs == 6);
            const double margin = 2.571 * std::sqrt(var / kPairs);
            m_result.clear = std::abs(m_result.percent) >= 2 && std::abs(mean) > margin && mean * m_result.percent > 0;
            m_result.same = !m_result.clear && std::abs(mean) + margin < 3;
            m_state = Done;
            m_set(m_before);
            emit changed();
            emit finished();
            return;
        }
        m_set(withBoost(m_phase));
    }
    emit changed();
}

QString BoostMeter::text() const {
    if (m_state == Running) return QString(tx("Messung läuft, %1 %. Spiel einfach weiter. Gezählt wird nur, solange das Spiel im Vordergrund ist.")).arg(percentDone());
    if (m_state == Aborted) return m_reason;
    if (m_state != Done) return {};
    if (m_result.same) return tx("Der Boost macht hier kaum einen Unterschied.");
    if (!m_result.clear) return tx("Kein eindeutiges Ergebnis, die FPS haben zu stark geschwankt. Bitte in einer ruhigen Szene wiederholen, am besten im Übungsmodus.");
    const auto fps = [](double v) { return formatNumber(v, 0); };
    const double d = m_result.on.avgFps - m_result.off.avgFps;
    return QString(tx("Ohne Boost %1 FPS, mit Boost %2 FPS (%3%4 FPS). Langsamste 1 %: %5 → %6 FPS.\n"))
               .arg(fps(m_result.off.avgFps), fps(m_result.on.avgFps), d >= 0 ? "+" : "−", formatNumber(std::abs(d), 1), fps(m_result.off.low1), fps(m_result.on.low1))
        + (d > 0 ? tx("Der Boost hilft hier messbar.") : tx("Der Boost bremst hier. Spiele dieses Spiel besser ohne."));
}
} // namespace titan
