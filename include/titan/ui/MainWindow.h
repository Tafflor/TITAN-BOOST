#pragma once
#include "titan/ui/Page.h"
#include <QMainWindow>
#include <QMap>
#include <QStackedWidget>
#include <QSystemTrayIcon>

namespace titan::ui {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(Application& app);
    void open(const QString& pageId);
    QStringList pageIds() const { return m_ids; }
    void showAndRaise();
    static unsigned activateMessage();
protected:
    void closeEvent(QCloseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool nativeEvent(const QByteArray&, void* message, qintptr* result) override;
private:
    void showUpdate();
    void onSample(const SystemSnapshot& s, const std::vector<float>& frames);
    Application& m_app;
    QWidget* m_sidebar;
    QLabel *m_brand, *m_quick, *m_game;
    QPushButton* m_update;
    QStackedWidget* m_stack;
    QStringList m_ids;
    QMap<QString, NavButton*> m_nav;
    QMap<QString, Page*> m_pages;
    QString m_current;
    QSystemTrayIcon m_tray;
    bool m_quit = false;
};

} // namespace titan::ui
