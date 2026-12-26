#include "titan/core/Language.h"
#include "titan/ui/Widgets.h"
#include "titan/monitoring/SystemInfo.h"
#include <QtWidgets>
#include <cmath>

namespace titan::ui {
namespace {
bool animationsOn() { return QApplication::isEffectEnabled(Qt::UI_AnimateMenu); }   // Windows-Einstellung "Animationseffekte"
/// Runder Achsenendwert: 1, 2, 2.5 oder 5 mal Zehnerpotenz.
double niceMax(double v) {
    if (v <= 0) return 1;
    const double p = std::pow(10, std::floor(std::log10(v)));
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0}) if (v <= m * p) return m * p;
    return 10 * p;
}
QString clock(double sec) { const int s = int(sec); return s >= 3600 ? QString::asprintf("%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60) : QString::asprintf("%d:%02d", s / 60, s % 60); }
}

QLabel* label(const QString& t, const char* style, bool wrap) {
    auto* l = new QLabel(t);
    l->setTextFormat(Qt::PlainText);
    if (style) l->setObjectName(style);
    l->setWordWrap(wrap);
    if (wrap) l->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    return l;
}
QPushButton* button(const QString& t, const char* style) {
    auto* b = new QPushButton(t);
    if (style) b->setObjectName(style);
    b->setCursor(Qt::PointingHandCursor);
    b->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    return b;
}
QString value(const std::optional<double>& v, const QString& unit, int d) { return v ? numberLocale().toString(*v, 'f', d) + " " + unit : QString(tx("nicht verfügbar")); }
QString percent(const std::optional<double>& v) { return v ? numberLocale().toString(*v, 'f', 0) + " %" : QString("–"); }

Card::Card(const QString& title, QWidget* parent) : QFrame(parent), body(new QVBoxLayout(this)) {
    setObjectName("card");
    body->setContentsMargins(20, 18, 20, 18);
    body->setSpacing(10);
    header = new QHBoxLayout;
    header->setSpacing(10);
    body->addLayout(header);
    if (!title.isEmpty()) { header->addWidget(label(title, "cardTitle")); header->addStretch(); }
}

CardGrid::CardGrid(int min, int max, QWidget* parent) : QWidget(parent), m_grid(new QGridLayout(this)), m_min(min), m_max(max) {
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setSpacing(16);
}
void CardGrid::add(QWidget* w) { m_items << w; w->setParent(this); m_cols = 0; arrange(); }
void CardGrid::resizeEvent(QResizeEvent* e) { QWidget::resizeEvent(e); arrange(); }
void CardGrid::arrange() {
    const int cols = std::clamp((width() + 16) / (m_min + 16), 1, std::min(m_max, std::max(1, int(m_items.size()))));
    if (cols == m_cols) return;
    m_cols = cols;
    for (auto* w : m_items) m_grid->removeWidget(w);
    for (int c = 0; c < m_max; ++c) m_grid->setColumnStretch(c, c < cols ? 1 : 0);
    for (int i = 0; i < m_items.size(); ++i) m_grid->addWidget(m_items[i], i / cols, i % cols);
}

Gauge::Gauge(const QString& caption, const QColor& c, QWidget* parent) : QWidget(parent), m_caption(caption), m_color(c) {
    setMinimumSize(130, 130);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_anim.setDuration(500);
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { m_shown = v.toDouble(); update(); });
}
void Gauge::setValue(const std::optional<double>& v) {
    m_value = v;
    setAccessibleName(m_caption + " " + percent(v));
    const double to = v.value_or(0);
    m_anim.stop();
    if (!isVisible() || !animationsOn() || std::abs(to - m_shown) < 0.5) { m_shown = to; update(); return; }
    m_anim.setStartValue(m_shown);
    m_anim.setEndValue(to);
    m_anim.start();
}
void Gauge::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double s = std::min(width(), height()) - 14.0;
    const QRectF r((width() - s) / 2, (height() - s) / 2, s, s);
    p.setPen(QPen(color::border, 9, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(r, 225 * 16, -270 * 16);
    if (m_value && m_shown > 0.3) {
        p.setPen(QPen(m_color, 9, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(r, 225 * 16, int(-270 * 16 * std::min(m_shown, 100.0) / 100));
    }
    QFont f = font();
    f.setPixelSize(int(s * 0.23));
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(color::text);
    p.drawText(rect().adjusted(0, -8, 0, -8), Qt::AlignCenter, m_value ? numberLocale().toString(m_shown, 'f', 0) + " %" : "–");
    f.setPixelSize(13);
    f.setWeight(QFont::Normal);
    p.setFont(f);
    p.setPen(color::muted);
    p.drawText(QRectF(r.left(), r.bottom() - s * 0.2, s, 20), Qt::AlignCenter, m_caption);
}

Chart::Chart(const QString& t, const QString& u, const QColor& c, QWidget* parent) : QWidget(parent), m_title(t), m_unit(u), m_color(c) {
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(t);
}
void Chart::append(double t, const std::optional<double>& v) {
    m_data.emplace_back(t, v);
    while (m_capacity > 0 && int(m_data.size()) > m_capacity) m_data.pop_front();
    if (isVisible()) update();
}
void Chart::setSeries(const std::vector<std::pair<double, std::optional<double>>>& s) { m_data.assign(s.begin(), s.end()); m_hover = -1; update(); }
void Chart::leaveEvent(QEvent*) { m_hover = -1; update(); }
void Chart::mouseMoveEvent(QMouseEvent* e) {
    const QRectF plot(44, 34, width() - 52, height() - 58);
    m_hover = -1;
    if (m_data.size() > 1 && plot.adjusted(-4, -30, 4, 30).contains(e->position())) {
        const double t0 = m_data.front().first, t1 = m_data.back().first;
        const double t = t0 + (e->position().x() - plot.left()) / plot.width() * (t1 - t0);
        double best = 1e300;
        for (int i = 0; i < int(m_data.size()); ++i)
            if (const double d = std::abs(m_data[size_t(i)].first - t); m_data[size_t(i)].second && d < best) { best = d; m_hover = i; }
    }
    update();
}
void Chart::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF plot(44, 34, width() - 52, height() - 58);
    double peak = 0;
    std::optional<double> last;
    for (const auto& d : m_data) if (d.second) { peak = std::max(peak, *d.second); last = d.second; }
    const double top = m_fixedMax > 0 ? m_fixedMax : niceMax(peak * 1.05);
    const int hover = m_hover < int(m_data.size()) ? m_hover : -1;

    QFont f = font();
    f.setPixelSize(13);
    p.setFont(f);
    p.setPen(color::muted);
    p.drawText(QRectF(4, 0, width() - 8, 24), Qt::AlignLeft | Qt::AlignVCenter, m_title);
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    p.setPen(color::text);
    QString right;
    if (hover >= 0) right = clock(m_data[size_t(hover)].first - m_data.front().first) + "   " + numberLocale().toString(*m_data[size_t(hover)].second, 'f', m_decimals) + " " + m_unit;
    else if (last) right = numberLocale().toString(*last, 'f', m_decimals) + " " + m_unit;
    p.drawText(QRectF(4, 0, width() - 12, 24), Qt::AlignRight | Qt::AlignVCenter, right);

    f.setPixelSize(11);
    f.setWeight(QFont::Normal);
    p.setFont(f);
    if (!last) {
        p.setPen(color::muted);
        f.setPixelSize(13);
        p.setFont(f);
        p.drawText(plot, Qt::AlignCenter | Qt::TextWordWrap, m_empty);
        return;
    }
    for (int i = 0; i <= 2; ++i) {
        const double y = plot.bottom() - plot.height() * i / 2;
        p.setPen(QPen(color::border, 1));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(color::muted);
        const double v = top * i / 2;
        p.drawText(QRectF(0, y - 8, 38, 16), Qt::AlignRight | Qt::AlignVCenter, numberLocale().toString(v, 'f', top / 2 == std::floor(top / 2) ? 0 : 1));
    }
    const double t0 = m_data.front().first, span = std::max(1e-9, m_data.back().first - t0);
    p.drawText(QRectF(plot.left(), plot.bottom() + 4, 80, 16), Qt::AlignLeft, "0:00");
    p.drawText(QRectF(plot.right() - 80, plot.bottom() + 4, 80, 16), Qt::AlignRight, clock(span));
    const auto pos = [&](const std::pair<double, std::optional<double>>& d) {
        return QPointF(plot.left() + (d.first - t0) / span * plot.width(), plot.bottom() - std::clamp(*d.second / top, 0.0, 1.0) * plot.height());
    };
    // Fehlende Messwerte bleiben Luecken und werden nicht verbunden.
    QPolygonF run;
    const auto flush = [&] {
        if (run.size() > 1) {
            QPainterPath area;
            area.addPolygon(run);
            area.lineTo(run.last().x(), plot.bottom());
            area.lineTo(run.first().x(), plot.bottom());
            QColor c = m_color;
            c.setAlpha(38);
            p.fillPath(area, c);
            p.setPen(QPen(m_color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(run);
        }
        run.clear();
    };
    for (const auto& d : m_data) { if (d.second) run << pos(d); else flush(); }
    flush();
    if (hover >= 0) {
        const QPointF h = pos(m_data[size_t(hover)]);
        p.setPen(QPen(color::muted, 1));
        p.drawLine(QPointF(h.x(), plot.top()), QPointF(h.x(), plot.bottom()));
        p.setPen(QPen(color::panel, 2));
        p.setBrush(m_color);
        p.drawEllipse(h, 5, 5);
    }
}

void CoreBars::paintEvent(QPaintEvent*) {
    if (m_v.empty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double w = (width() + 2.0) / double(m_v.size()), h = height() - 18.0;
    QFont f = font();
    f.setPixelSize(10);
    p.setFont(f);
    for (size_t i = 0; i < m_v.size(); ++i) {
        const QRectF full(double(i) * w, 0, w - 2, h);
        p.setPen(Qt::NoPen);
        p.setBrush(color::raised);
        p.drawRoundedRect(full, 3, 3);
        const double bar = std::max(2.0, h * m_v[i] / 100);
        p.setBrush(color::cpu);
        p.drawRoundedRect(QRectF(full.left(), h - bar, full.width(), bar), 3, 3);
        p.setPen(color::muted);
        if (w >= 14) p.drawText(QRectF(full.left() - 2, h + 3, full.width() + 4, 14), Qt::AlignCenter, QString::number(i));
    }
}
bool CoreBars::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip && !m_v.empty()) {
        auto* h = static_cast<QHelpEvent*>(e);
        const size_t i = std::min(m_v.size() - 1, size_t(std::max(0, h->pos().x()) * int(m_v.size()) / std::max(1, width())));
        QToolTip::showText(h->globalPos(), QString("Thread %1: %2 %").arg(i).arg(formatNumber(m_v[i], 0)), this);
        return true;
    }
    return QWidget::event(e);
}

Toggle::Toggle(const QString& name, QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(name);
    setFixedSize(44, 24);
    m_anim.setDuration(140);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { m_pos = v.toDouble(); update(); });
    connect(this, &QAbstractButton::toggled, this, [this](bool on) {
        m_anim.stop();
        if (!isVisible() || !animationsOn()) { m_pos = on; update(); return; }
        m_anim.setStartValue(m_pos);
        m_anim.setEndValue(on ? 1.0 : 0.0);
        m_anim.start();
    });
}
void Toggle::setSilently(bool on) { const QSignalBlocker b(this); setChecked(on); m_anim.stop(); m_pos = on; update(); }
void Toggle::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(1.5, 1.5, width() - 3, height() - 3);
    p.setPen(QPen(hasFocus() ? color::text : isChecked() ? color::cpu : color::faint, 1.2));
    p.setBrush(isChecked() ? (isEnabled() ? color::cpu : color::accentOff) : color::raised);
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
    p.setPen(Qt::NoPen);
    p.setBrush(!isEnabled() ? color::muted : isChecked() ? QColor(Qt::white) : color::knob);
    p.drawEllipse(QPointF(12 + m_pos * (width() - 24), height() / 2.0), 7, 7);
}

BoostButton::BoostButton(QWidget* parent) : QAbstractButton(parent) {
    setText("BOOST");
    setAccessibleName(tx("System analysieren und Optimierungen vorschlagen"));
    setCursor(Qt::PointingHandCursor);
    setFixedSize(190, 190);
    m_glow.setStartValue(0.0);
    m_glow.setEndValue(1.0);
    m_glow.setDuration(220);
    connect(&m_glow, &QVariantAnimation::valueChanged, this, [this] { update(); });
}
void BoostButton::setBusy(bool b, int pct) { m_busy = b; m_percent = pct; setEnabled(!b); update(); }
void BoostButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF c(width() / 2.0, height() / 2.0);
    const double g = m_glow.currentValue().toDouble();
    QLinearGradient grad(0, 0, width(), height());
    grad.setColorAt(0, QColor(0x39, 0x87, 0xe5));
    grad.setColorAt(1, QColor(0x7c, 0x4d, 0xff));
    p.setPen(QPen(color::border, 6));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(c, 88, 88);
    p.setPen(QPen(grad, 6, Qt::SolidLine, Qt::RoundCap));
    if (m_busy) p.drawArc(QRectF(c.x() - 88, c.y() - 88, 176, 176), 90 * 16, int(-360 * 16 * m_percent / 100.0));
    else { p.setOpacity(0.55 + 0.45 * g); p.drawEllipse(c, 88, 88); p.setOpacity(1); }
    p.setPen(hasFocus() ? QPen(color::text, 2) : QPen(Qt::NoPen));
    p.setBrush(isDown() || m_busy ? QBrush(color::busy) : QBrush(grad));
    p.drawEllipse(c, 74, 74);
    p.setPen(Qt::white);
    if (m_busy) {
        QFont f = font();
        f.setPixelSize(30);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.drawText(rect(), Qt::AlignCenter, QString::number(m_percent) + " %");
        return;
    }
    p.setFont(iconFont(34));
    p.drawText(rect().adjusted(0, -38, 0, -38), Qt::AlignCenter, QString(QChar(glyph::boost)));
    QFont f = font();
    f.setPixelSize(23);
    f.setWeight(QFont::Bold);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
    p.setFont(f);
    p.drawText(rect().adjusted(0, 28, 0, 28), Qt::AlignCenter, text());
}

NavButton::NavButton(char16_t icon, const QString& text, QWidget* parent) : QPushButton(parent), m_icon(icon), m_text(text) {
    setObjectName("nav");
    setCheckable(true);
    setAutoExclusive(true);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(text);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}
void NavButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (isChecked() || underMouse()) {
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? color::navActive : color::raised);
        p.drawRoundedRect(rect(), 8, 8);
    }
    if (hasFocus()) { p.setPen(QPen(color::cpu, 1)); p.setBrush(Qt::NoBrush); p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 8, 8); }
    p.setFont(iconFont(17));
    p.setPen(isChecked() ? color::accentText : color::muted);
    p.drawText(m_compact ? rect() : QRect(12, 0, 24, height()), Qt::AlignCenter, QString(QChar(m_icon)));
    if (m_compact) return;
    p.setFont(font());
    p.setPen(isChecked() ? color::text : color::nav);
    p.drawText(rect().adjusted(48, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, m_text);
}

Table::Table(const QStringList& h, int stretch, QWidget* parent) : QTableWidget(0, int(h.size()), parent) {
    setHorizontalHeaderLabels(h);
    verticalHeader()->hide();
    verticalHeader()->setDefaultSectionSize(38);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    for (int i = 0; i < h.size(); ++i) horizontalHeader()->setSectionResizeMode(i, i == stretch ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    setShowGrid(false);
    setAlternatingRowColors(false);
    setSelectionBehavior(SelectRows);
    setSelectionMode(SingleSelection);
    setEditTriggers(NoEditTriggers);
    setWordWrap(false);
    setTextElideMode(Qt::ElideMiddle);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(model(), &QAbstractItemModel::rowsInserted, this, [this] { updateGeometry(); });
    connect(model(), &QAbstractItemModel::rowsRemoved, this, [this] { updateGeometry(); });
}
void Table::setColumnWidthFixed(int col, int px) { horizontalHeader()->setSectionResizeMode(col, QHeaderView::Fixed); setColumnWidth(col, px); }
QSize Table::sizeHint() const { return {600, 40 + 38 * std::clamp(rowCount(), 1, m_max) + 4}; }
QTableWidgetItem* Table::set(int row, int col, const QString& text, const QVariant& userData, bool right) {
    auto* it = item(row, col);
    if (!it) { it = new QTableWidgetItem; setItem(row, col, it); }
    it->setText(text);
    it->setToolTip(text.size() > 24 ? text : QString());
    if (userData.isValid()) it->setData(Qt::UserRole, userData);
    it->setTextAlignment((right ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return it;
}

InfoRow::InfoRow(char16_t icon, const QColor& c, const QString& title, const QString& detail, QWidget* parent) : QWidget(parent), row(new QHBoxLayout(this)) {
    row->setContentsMargins(0, 6, 0, 6);
    row->setSpacing(14);
    auto* i = new QLabel(QString(QChar(icon)));
    i->setFont(iconFont(18));
    i->setStyleSheet(QString("color:%1; font-family:'Segoe MDL2 Assets'; font-size:18px;").arg(c.name()));
    i->setFixedWidth(22);
    row->addWidget(i, 0, Qt::AlignTop);
    auto* v = new QVBoxLayout;
    v->setSpacing(2);
    v->addWidget(label(title, nullptr, true));
    if (!detail.isEmpty()) v->addWidget(label(detail, "muted", true));
    row->addLayout(v, 1);
}

void clearLayout(QLayout* l) {
    while (auto* it = l->takeAt(0)) {
        if (auto* w = it->widget()) { w->hide(); w->deleteLater(); }
        if (auto* s = it->layout()) clearLayout(s);
        delete it;
    }
}
QWidget* option(const QString& title, const QString& detail, QWidget* control) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 4, 0, 4);
    h->setSpacing(16);
    auto* v = new QVBoxLayout;
    v->setSpacing(2);
    v->addWidget(label(title, nullptr, true));
    v->addWidget(label(detail, "muted", true));
    h->addLayout(v, 1);
    h->addWidget(control);
    return w;
}
bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& yes) {
    QMessageBox b(QMessageBox::NoIcon, title, text, QMessageBox::NoButton, parent);
    b.setTextFormat(Qt::PlainText);
    auto* ok = b.addButton(yes, QMessageBox::AcceptRole);
    b.setDefaultButton(b.addButton(tx("Abbrechen"), QMessageBox::RejectRole));
    b.exec();
    return b.clickedButton() == ok;
}
void notify(QWidget* parent, const QString& title, const QString& text) {
    QMessageBox b(QMessageBox::NoIcon, title, text, QMessageBox::Ok, parent);
    b.setTextFormat(Qt::PlainText);
    b.exec();
}
} // namespace titan::ui
