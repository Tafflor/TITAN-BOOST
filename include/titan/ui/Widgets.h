#pragma once
#include "titan/core/Language.h"
#include "titan/ui/Theme.h"
#include <QAbstractButton>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <optional>
#include <deque>

namespace titan::ui {

QLabel* label(const QString& text, const char* style = nullptr, bool wrap = false);
QPushButton* button(const QString& text, const char* style = nullptr);
/// Zeile mit Titel, Erklaerung und Bedienelement rechts.
QWidget* option(const QString& title, const QString& detail, QWidget* control);
QString percent(const std::optional<double>& v);
QString value(const std::optional<double>& v, const QString& unit, int decimals = 0);

/// Karte mit abgerundeten Ecken und optionaler Ueberschrift.
class Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(const QString& title = {}, QWidget* parent = nullptr);
    QVBoxLayout* body;
    QHBoxLayout* header = nullptr;
};

/// Ordnet Karten je nach Breite in mehr oder weniger Spalten an.
class CardGrid : public QWidget {
    Q_OBJECT
public:
    explicit CardGrid(int minColumnWidth, int maxColumns = 4, QWidget* parent = nullptr);
    void add(QWidget* w);
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    void arrange();
    QGridLayout* m_grid;
    QList<QWidget*> m_items;
    int m_min, m_max, m_cols = 0;
};

/// Animierte Ringanzeige fuer 0 bis 100 Prozent.
class Gauge : public QWidget {
    Q_OBJECT
public:
    Gauge(const QString& caption, const QColor& c, QWidget* parent = nullptr);
    void setValue(const std::optional<double>& v);
    QSize sizeHint() const override { return {150, 150}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_caption;
    QColor m_color;
    std::optional<double> m_value;
    double m_shown = 0;
    QVariantAnimation m_anim;
};

/// Liniendiagramm einer Groesse mit Achse und Fadenkreuz.
class Chart : public QWidget {
    Q_OBJECT
public:
    Chart(const QString& title, const QString& unit, const QColor& c, QWidget* parent = nullptr);
    void setFixedMax(double max) { m_fixedMax = max; }
    void setCapacity(int n) { m_capacity = n; }
    void setDecimals(int n) { m_decimals = n; }
    void append(double t, const std::optional<double>& v);
    void setSeries(const std::vector<std::pair<double, std::optional<double>>>& s);
    void setEmptyText(const QString& s) { m_empty = s; update(); }
    void clear() { m_data.clear(); update(); }
    QSize sizeHint() const override { return {320, 170}; }
    QSize minimumSizeHint() const override { return {200, 140}; }
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
private:
    QString m_title, m_unit, m_empty = tx("Noch keine Daten");
    QColor m_color;
    std::deque<std::pair<double, std::optional<double>>> m_data;
    double m_fixedMax = 0;
    int m_capacity = 0, m_decimals = 0, m_hover = -1;
};

/// Auslastung je CPU-Thread als kleine Balken.
class CoreBars : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
    void setValues(const std::vector<double>& v) { m_v = v; update(); }
    QSize sizeHint() const override { return {320, 120}; }
protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent* e) override;
private:
    std::vector<double> m_v;
};

class Toggle : public QAbstractButton {
    Q_OBJECT
public:
    explicit Toggle(const QString& accessible, QWidget* parent = nullptr);
    /// Setzt den Zustand ohne toggled-Signal.
    void setSilently(bool on);
    QSize sizeHint() const override { return {44, 24}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QVariantAnimation m_anim;
    double m_pos = 0;
};

class BoostButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit BoostButton(QWidget* parent = nullptr);
    void setBusy(bool busy, int percent = 0);
    QSize sizeHint() const override { return {190, 190}; }
protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override { m_glow.setDirection(QAbstractAnimation::Forward); m_glow.start(); }
    void leaveEvent(QEvent*) override { m_glow.setDirection(QAbstractAnimation::Backward); m_glow.start(); }
private:
    QVariantAnimation m_glow;
    bool m_busy = false;
    int m_percent = 0;
};

class NavButton : public QPushButton {
    Q_OBJECT
public:
    NavButton(char16_t icon, const QString& text, QWidget* parent = nullptr);
    void setCompact(bool c) { m_compact = c; setToolTip(c ? m_text : QString()); update(); }
    QSize sizeHint() const override { return {m_compact ? 44 : 200, 38}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    char16_t m_icon;
    QString m_text;
    bool m_compact = false;
};

/// Tabelle, deren Zeilen vollstaendig sichtbar sind; gescrollt wird die Seite.
class Table : public QTableWidget {
    Q_OBJECT
public:
    explicit Table(const QStringList& headers, int stretchColumn = 0, QWidget* parent = nullptr);
    QTableWidgetItem* set(int row, int col, const QString& text, const QVariant& data = {}, bool right = false);
    void setColumnWidthFixed(int col, int px);
    void setMaxVisibleRows(int n) { m_max = n; updateGeometry(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {200, sizeHint().height()}; }
private:
    int m_max = 14;
};

/// Zeile mit Symbol, Titel und Erklaerung.
class InfoRow : public QWidget {
    Q_OBJECT
public:
    InfoRow(char16_t icon, const QColor& c, const QString& title, const QString& detail, QWidget* parent = nullptr);
    QHBoxLayout* row;
};

void clearLayout(QLayout* l);
bool confirm(QWidget* parent, const QString& title, const QString& text, const QString& yes);
void notify(QWidget* parent, const QString& title, const QString& text);

} // namespace titan::ui
