#pragma once
#include "titan/core/Application.h"
#include <QTimer>
#include <QWidget>

namespace titan::ui {

/// Kleine Anzeige ueber dem Spiel. Ein eigenes, fuer Maus und Tastatur durchlaessiges Fenster, das nie in das Spiel eingreift.
class Overlay : public QWidget {
    Q_OBJECT
public:
    enum Corner { TopLeft, TopRight, BottomLeft, BottomRight };
    struct Row { QString name, value; QColor color; };
    explicit Overlay(Application& app);
    void onSample(const SystemSnapshot& s, const std::vector<float>& frames);
    void setRows(const QList<Row>& rows);
    /// Zeigt das Fenster in der gewaehlten Ecke des Bildschirms, auf dem window liegt.
    void placeOver(HWND window, int corner);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void check();
    Application& m_app;
    QTimer m_timer;
    QList<Row> m_rows;
};

} // namespace titan::ui
