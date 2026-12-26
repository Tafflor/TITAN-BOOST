#pragma once
#include <optional>
#include <QtGlobal>

namespace titan {

/// Meldet, wenn eine Temperatur mindestens 10 s ueber der Grenze liegt.
/// Danach erst wieder nach dem Abkuehlen um 5 Grad und fruehestens nach 10 Minuten.
class TempGuard {
public:
    bool add(std::optional<double> temp, double limit, qint64 nowMs) {
        if (!temp) { m_since = -1; return false; }
        if (*temp < limit - 5) m_armed = true;
        if (*temp < limit) { m_since = -1; return false; }
        if (m_since < 0) m_since = nowMs;
        if (!m_armed || nowMs - m_since < 10'000 || (m_last >= 0 && nowMs - m_last < 600'000)) return false;
        m_armed = false;
        m_last = nowMs;
        return true;
    }
private:
    bool m_armed = true;
    qint64 m_since = -1, m_last = -1;
};

} // namespace titan
