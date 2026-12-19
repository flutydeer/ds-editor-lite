#ifndef WINDOWPLACEMENT_H
#define WINDOWPLACEMENT_H

#include <QByteArray>
#include <QObject>
#include <QRect>
#include <QHash>
#include <QSize>
#include <QTimer>

class QEvent;
class QScreen;
class QWindow;

class WindowPlacement final : public QObject {
public:
    explicit WindowPlacement(QWindow &window);
    ~WindowPlacement() override;

    // Restores geometry when available, otherwise places the window on the
    // screen under the cursor. preferredSize overrides the built-in default
    // window size for the "no saved geometry" case.
    void restoreOrPlace(const QByteArray &geometry, const QSize &preferredSize = {});
    [[nodiscard]] QByteArray saveGeometry() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void connectScreen(QScreen *screen);
    void syncScreens();
    bool restoreGeometry(const QByteArray &geometry);
    void scheduleCorrection();
    void ensureVisible();
    void placeDefault(const QSize &preferredSize);
    [[nodiscard]] QRect placementGeometry() const;
    [[nodiscard]] QScreen *screenForGeometry(const QRect &geometry) const;
    [[nodiscard]] static QRect constrainedGeometry(const QRect &geometry,
                                                   const QRect &availableGeometry);

    QWindow &m_window;
    QRect m_normalGeometry;
    QRect m_beforeMinimize;
    QHash<QScreen *, QRect> m_workAreas;
    QTimer m_correctionTimer;
    bool m_fitPending = true;
};

#endif // WINDOWPLACEMENT_H
