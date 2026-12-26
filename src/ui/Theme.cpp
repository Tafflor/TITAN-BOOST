#include "titan/ui/Theme.h"
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace titan::ui {
QFont iconFont(int px) { QFont f("Segoe MDL2 Assets"); f.setPixelSize(px); return f; }

namespace {
bool g_light = false;
// Farben des Stylesheets: dunkles Design und ihr Gegenstueck im hellen.
constexpr const char* kLight[][2] = {
    {"#101217", "#f3f5f9"}, {"#14161d", "#ffffff"}, {"#171a21", "#ffffff"}, {"#2a2f3b", "#dde2ea"}, {"#9aa3b5", "#5b6477"},
    {"#1f232d", "#f3f5f9"}, {"#353b49", "#c5ccd8"}, {"#282d39", "#e6ebf3"}, {"#1a1d25", "#e9edf3"}, {"#6a7283", "#8a93a5"},
    {"#22262f", "#e6eaf1"}, {"#6ea8f0", "#1f63b8"}, {"#9cc4f7", "#164a8c"}, {"#10131a", "#eef1f6"}, {"#3987e5", "#2a78d6"},
    {"#24324d", "#d9e6fa"}, {"#eff1f6", "#1a2030"}, {"#12151b", "#ffffff"}, {"#1a1e27", "#f0f3f8"}, {"#566075", "#8a94a8"},
    {"#8fb8f5", "#1f63b8"}, {"#465066", "#a3adbf"}, {"#2b3f63", "#d3e2f9"}, {":/resources/arrow.png", ":/resources/arrow_light.png"}};
QColor pick(const char* dark, const char* light) { return QColor(QLatin1String(g_light ? light : dark)); }
} // namespace
bool lightTheme() { return g_light; }

void applyTheme(QApplication& app, bool light) {
    g_light = light;
    color::bg = pick("#101217", "#f3f5f9");
    color::sidebar = pick("#14161d", "#ffffff");
    color::panel = pick("#171a21", "#ffffff");
    color::raised = pick("#1f232d", "#eef1f6");
    color::border = pick("#2a2f3b", "#dde2ea");
    color::text = pick("#eff1f6", "#1a2030");
    color::muted = pick("#9aa3b5", "#5b6477");
    color::faint = pick("#566075", "#8a94a8");
    color::accentOff = pick("#2b3f63", "#b9cdea");
    color::accentText = pick("#8fb8f5", "#1f63b8");
    color::navActive = pick("#222b40", "#e3ecfa");
    color::nav = pick("#c3c9d6", "#3c4558");
    color::knob = pick("#eff1f6", "#5b6477");
    color::track = pick("#10131a", "#e6eaf1");
    color::busy = pick("#1f232d", "#3a4358");
    color::cpu = pick("#3987e5", "#2a78d6");
    color::gpu = pick("#199e70", "#14855c");
    color::ram = pick("#9b6bff", "#7a46e0");
    color::fps = pick("#c98500", "#b87400");
    color::good = pick("#3cc47c", "#1a7f4b");
    color::warning = pick("#f2b13c", "#9a5f00");
    color::critical = pick("#f06a6a", "#c53434");
    app.setStyle(QStyleFactory::create("Fusion"));
    QFont f("Segoe UI");
    f.setPixelSize(14);
    app.setFont(f);
    QPalette p;
    p.setColor(QPalette::Window, color::bg);
    p.setColor(QPalette::WindowText, color::text);
    p.setColor(QPalette::Base, color::panel);
    p.setColor(QPalette::AlternateBase, color::raised);
    p.setColor(QPalette::Text, color::text);
    p.setColor(QPalette::Button, color::raised);
    p.setColor(QPalette::ButtonText, color::text);
    p.setColor(QPalette::Highlight, pick("#2b3f63", "#d3e2f9"));
    p.setColor(QPalette::HighlightedText, color::text);
    p.setColor(QPalette::ToolTipBase, color::raised);
    p.setColor(QPalette::ToolTipText, color::text);
    p.setColor(QPalette::PlaceholderText, color::muted);
    p.setColor(QPalette::Link, color::cpu);
    for (auto r : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText}) p.setColor(QPalette::Disabled, r, pick("#6a7283", "#8a93a5"));
    app.setPalette(p);
    QString sheet = R"(
QScrollArea, QScrollArea > QWidget > QWidget#page { background: #101217; border: none; }
QWidget#sidebar { background: #14161d; border-right: 1px solid #2a2f3b; }
QWidget#topbar { background: #101217; border-bottom: 1px solid #2a2f3b; }
QFrame#card { background: #171a21; border: 1px solid #2a2f3b; border-radius: 12px; }
QLabel#title { font-size: 26px; font-weight: 600; }
QLabel#cardTitle { font-size: 15px; font-weight: 600; }
QLabel#muted { color: #9aa3b5; }
QLabel#big { font-size: 28px; font-weight: 600; }
QPushButton { background: #1f232d; border: 1px solid #353b49; border-radius: 8px; padding: 8px 16px; min-height: 18px; }
QPushButton:hover { background: #282d39; }
QPushButton:pressed { background: #1a1d25; }
QPushButton:focus { border-color: #3987e5; }
QPushButton:disabled { color: #6a7283; background: #171a21; border-color: #2a2f3b; }
QPushButton#primary { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #2b6fc9,stop:1 #6d45d9); border: 1px solid #4a6fd0; color: white; font-weight: 600; }
QPushButton#primary:hover { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #3479d4,stop:1 #7a52e4); }
QPushButton#primary:focus { border-color: palette(text); }
QPushButton#primary:disabled { background: #22262f; border-color: #2a2f3b; color: #6a7283; }
QPushButton#nav { background: transparent; border: none; border-radius: 8px; text-align: left; padding: 0; }
QPushButton#link { background: transparent; border: none; color: #6ea8f0; padding: 4px 0; text-align: left; }
QPushButton#link:hover { color: #9cc4f7; }
QLineEdit, QComboBox, QSpinBox { background: #10131a; border: 1px solid #353b49; border-radius: 8px; padding: 7px 10px; min-height: 18px; }
QLineEdit:focus, QComboBox:focus { border-color: #3987e5; }
QComboBox::drop-down { border: none; width: 28px; }
QComboBox::down-arrow { image: url(:/resources/arrow.png); width: 14px; height: 14px; }
QComboBox QAbstractItemView { background: #1f232d; border: 1px solid #353b49; outline: none; padding: 4px; }
QTableWidget { background: transparent; border: none; gridline-color: transparent; outline: none; alternate-background-color: #1a1d25; }
QTableWidget::item { padding: 0 8px; border-bottom: 1px solid #22262f; }
QTableWidget::item:selected { background: #24324d; color: #eff1f6; }
QListWidget#reports { background: transparent; border: none; outline: none; }
QListWidget#reports::item { padding: 8px 10px; border-radius: 8px; }
QListWidget#reports::item:hover { background: #1a1e27; }
QListWidget#reports::item:selected { background: #24324d; color: #eff1f6; }
QTreeView { background: #12151b; border: 1px solid #2a2f3b; border-radius: 8px; outline: none; }
QTreeView::item { height: 30px; padding: 0 6px; border: none; }
QTreeView::item:hover { background: #1a1e27; }
QTreeView::item:selected { background: #24324d; color: #eff1f6; }
QPushButton:checked { background: #24324d; border-color: #3987e5; }
QHeaderView { background: transparent; }
QHeaderView::section { background: transparent; color: #9aa3b5; border: none; border-bottom: 1px solid #353b49; padding: 6px 8px; }
QTableCornerButton::section { background: transparent; border: none; }
QProgressBar { background: #10131a; border: none; border-radius: 4px; max-height: 8px; min-height: 8px; }
QProgressBar::chunk { background: #3987e5; border-radius: 4px; }
QCheckBox, QRadioButton { spacing: 10px; }
QRadioButton { padding: 4px 0; }
QRadioButton::indicator { width: 12px; height: 12px; border: 1px solid #566075; border-radius: 7px; background: #10131a; }
QRadioButton::indicator:checked { border: 4px solid #3987e5; background: #ffffff; width: 6px; height: 6px; }
QRadioButton::indicator:hover, QCheckBox::indicator:hover, QCheckBox::indicator:focus, QRadioButton::indicator:focus { border-color: #8fb8f5; }
QCheckBox::indicator { width: 18px; height: 18px; border: 1px solid #566075; border-radius: 5px; background: #10131a; }
QCheckBox::indicator:checked { background: #3987e5; border-color: #3987e5; image: url(:/resources/check.png); }
QCheckBox::indicator:disabled { border-color: #353b49; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle { background: #353b49; border-radius: 3px; min-height: 32px; min-width: 32px; }
QScrollBar::handle:hover { background: #465066; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: transparent; border: none; width: 0; height: 0; }
QToolTip { background: #1f232d; color: #eff1f6; border: 1px solid #353b49; padding: 6px; }
QMenu { background: #1f232d; border: 1px solid #353b49; padding: 4px; }
QMenu::item { padding: 6px 20px; border-radius: 4px; }
QMenu::item:selected { background: #2b3f63; }
)";
    if (light) for (const auto& [d, l] : kLight) sheet.replace(QLatin1String(d), QLatin1String(l));
    app.setStyleSheet(sheet);
}
} // namespace titan::ui
