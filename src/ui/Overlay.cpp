#include "titan/core/Language.h"
#include "titan/ui/Overlay.h"
#include "titan/ui/Widgets.h"
#include "titan/platform/ProcessService.h"
#include <QPainter>

namespace titan::ui {
// Liegt ueber dem Spiel und bleibt deshalb auch im hellen Design dunkel.
static const QColor kText(0xef, 0xf1, 0xf6), kMuted(0x9a, 0xa3, 0xb5), kCritical(0xf0, 0x6a, 0x6a);
namespace { constexpr int kRow = 20, kPad = 10; }

Overlay::Overlay(Application& a)
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint), m_app(a) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setWindowTitle("TITAN BOOST Overlay");
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &Overlay::check);
    m_timer.start();
}

QSize Overlay::sizeHint() const { return {150, 2 * kPad + kRow * int(std::max<qsizetype>(1, m_rows.size()))}; }

void Overlay::check() {
    const bool on = m_app.settings.overlay() && m_app.gaming.gameRunning() && !m_rows.isEmpty() && win::foregroundPid() == m_app.gaming.currentPid();
    if (on) placeOver(GetForegroundWindow(), m_app.settings.overlayCorner());
    else if (isVisible()) hide();
}

void Overlay::placeOver(HWND window, int corner) {
    MONITORINFO mi{sizeof mi};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
    resize(sizeHint());
    if (!isVisible()) show();
    const HWND me = reinterpret_cast<HWND>(winId());
    RECT r{};
    GetWindowRect(me, &r);
    const int w = r.right - r.left, h = r.bottom - r.top, gap = 16;
    const int x = corner == TopRight || corner == BottomRight ? mi.rcMonitor.right - w - gap : mi.rcMonitor.left + gap;
    const int y = corner == BottomLeft || corner == BottomRight ? mi.rcMonitor.bottom - h - gap : mi.rcMonitor.top + gap;
    SetWindowPos(me, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

void Overlay::setRows(const QList<Row>& rows) {
    m_rows = rows;
    if (size() != sizeHint()) resize(sizeHint());
    update();
}

void Overlay::onSample(const SystemSnapshot& s, const std::vector<float>& frames) {
    if (!m_app.settings.overlay() || !m_app.gaming.gameRunning()) { m_rows.clear(); return; }
    const auto f = computeFrameStats(frames);
    const auto* g = s.mainGpu();
    const auto temp = g ? g->tempC : std::nullopt;
    const bool allowed = m_app.fps.status() == FpsMonitor::Status::Running;
    QList<Row> rows{{"FPS", f.frames ? QString::number(f.avgFps, 'f', 0) : allowed ? "–" : tx("Admin nötig"), kText},
                    {"CPU", percent(s.cpu.load), kText}, {"GPU", percent(g ? g->load : std::nullopt), kText}};
    if (temp) {
        const bool hot = *temp >= m_app.settings.tempLimit();
        rows << Row{tx("GPU-Temp."), (hot ? "! " : "") + value(temp, "°C"), hot ? kCritical : kText};
    }
    rows << Row{"RAM", percent(s.ram.load), kText};
    setRows(rows);
}

void Overlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x10, 0x12, 0x17, 200));
    p.drawRoundedRect(rect(), 8, 8);
    for (int i = 0; i < m_rows.size(); ++i) {
        const QRect r(kPad, kPad + i * kRow, width() - 2 * kPad, kRow);
        QFont f = font();
        f.setPixelSize(13);
        p.setFont(f);
        p.setPen(kMuted);
        p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, m_rows[i].name);
        f.setBold(true);
        p.setFont(f);
        p.setPen(m_rows[i].color);
        p.drawText(r, Qt::AlignRight | Qt::AlignVCenter, m_rows[i].value);
    }
}
} // namespace titan::ui
