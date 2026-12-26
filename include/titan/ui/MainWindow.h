#pragma once
#include "titan/ui/Overlay.h"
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
    /// Ende von exec(), nach dem das Fenster in neuer Sprache oder neuem Design wieder aufgebaut wird.
    static constexpr int kRestyle = 1000;
    QString currentPage() const { return m_current; }
protected:
    void closeEvent(QCloseEvent*) override;
    void showEvent(QShowEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool nativeEvent(const QByteArray&, void* message, qintptr* result) override;
private:
    void showUpdate();
    /// Windows-Meldung. click laeuft, wenn man sie anklickt.
    void tell(const QString& title, const QString& text, std::function<void()> click);
    void startGameBoost();
    void refreshGame();
    void refreshUpdate();
    void onSample(const SystemSnapshot& s, const std::vector<float>& frames);
    Application& m_app;
    QWidget* m_sidebar;
    QLabel *m_brand, *m_version, *m_quick;
    QPushButton *m_update, *m_gameBoost, *m_admin = nullptr;
    std::function<void()> m_onMessage;   // worauf sich die letzte Windows-Meldung bezieht
    QStackedWidget* m_stack;
    QStringList m_ids;
    QMap<QString, NavButton*> m_nav;
    QMap<QString, Page*> m_pages;
    QString m_current;
    QSystemTrayIcon m_tray;
    Overlay m_overlay;
    bool m_quit = false;
};

} // namespace titan::ui
