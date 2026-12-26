#include "titan/ui/Theme.h"
#include <QApplication>
#include <QPalette>
#include <QStyleFactory>

namespace titan::ui {
QFont iconFont(int px) { QFont f("Segoe MDL2 Assets"); f.setPixelSize(px); return f; }

void applyTheme(QApplication& app) {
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
    p.setColor(QPalette::Highlight, QColor(0x2b, 0x3f, 0x63));
    p.setColor(QPalette::HighlightedText, color::text);
    p.setColor(QPalette::ToolTipBase, color::raised);
    p.setColor(QPalette::ToolTipText, color::text);
    p.setColor(QPalette::PlaceholderText, color::muted);
    p.setColor(QPalette::Link, color::cpu);
    for (auto r : {QPalette::Text, QPalette::ButtonText, QPalette::WindowText}) p.setColor(QPalette::Disabled, r, QColor(0x6a, 0x72, 0x83));
    app.setPalette(p);
    app.setStyleSheet(R"(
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
QPushButton#primary { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #2b6fc9,stop:1 #6d45d9); border: 1px solid #4a6fd0; font-weight: 600; }
QPushButton#primary:hover { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #3479d4,stop:1 #7a52e4); }
QPushButton#primary:focus { border-color: #ffffff; }
QPushButton#primary:disabled { background: #22262f; border-color: #2a2f3b; }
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
)");
}
} // namespace titan::ui
