#include "WindowPlacement.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QScreen>
#include <QWidget>
#include <QWindow>

#include <algorithm>
#include <utility>

namespace {
    constexpr QSize largeDefaultSize{1536, 816};
    constexpr QSize compactDefaultSize{1366, 768};

    QRect availableGeometry(const QScreen *screen) {
        if (!screen)
            return {};
        const auto available = screen->availableGeometry();
        return available.isValid() ? available : screen->geometry();
    }

    qint64 intersectionArea(const QRect &first, const QRect &second) {
        const auto intersection = first.intersected(second);
        if (intersection.isEmpty())
            return 0;
        return static_cast<qint64>(intersection.width()) * intersection.height();
    }
}

WindowPlacement::WindowPlacement(QWindow &window) : m_window(window) {
    m_correctionTimer.setSingleShot(true);
    connect(&m_correctionTimer, &QTimer::timeout, this, &WindowPlacement::ensureVisible);

    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        connectScreen(screen);
        scheduleCorrection();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *screen) {
        QObject::disconnect(screen, nullptr, this, nullptr);
        m_connectedScreens.remove(screen);
        syncScreens();
        scheduleCorrection();
    });

    syncScreens();
    m_window.installEventFilter(this);
}

WindowPlacement::~WindowPlacement() {
    m_window.removeEventFilter(this);
}

void WindowPlacement::restoreOrPlace(const QByteArray &geometry, const QSize &preferredSize) {
    // Existing preferences use Qt's QWidget geometry format, including screen and state.
    QWidget saved;
    if (!geometry.isEmpty() && saved.restoreGeometry(geometry)) {
        const auto normal = saved.normalGeometry();
        m_normalGeometry = normal.isValid() ? normal : saved.geometry();
        m_window.setScreen(saved.screen());
        m_window.setGeometry(m_normalGeometry);
        m_window.setWindowStates(saved.windowState() & ~Qt::WindowMinimized);
    } else {
        placeDefault(preferredSize);
        m_normalGeometry = m_window.geometry();
    }
    ensureVisible();
    scheduleCorrection();
}

QByteArray WindowPlacement::saveGeometry() const {
    QWidget saved;
    saved.setScreen(m_window.screen());
    saved.setGeometry(placementGeometry());
    saved.setWindowState(m_window.windowStates());
    return saved.saveGeometry();
}

bool WindowPlacement::eventFilter(QObject *watched, QEvent *event) {
    if (watched == &m_window) {
        if ((event->type() == QEvent::Move || event->type() == QEvent::Resize) &&
            m_window.windowStates() == Qt::WindowNoState && m_window.geometry().isValid())
            m_normalGeometry = m_window.geometry();
        if (event->type() == QEvent::Show || event->type() == QEvent::WindowStateChange)
            scheduleCorrection();
    }
    return QObject::eventFilter(watched, event);
}

void WindowPlacement::connectScreen(QScreen *screen) {
    if (!screen || m_connectedScreens.contains(screen))
        return;

    m_connectedScreens.insert(screen);
    connect(screen, &QScreen::geometryChanged, this, [this] { scheduleCorrection(); });
    connect(screen, &QScreen::availableGeometryChanged, this, [this] { scheduleCorrection(); });
    connect(screen, &QObject::destroyed, this, [this, screen] {
        m_connectedScreens.remove(screen);
        scheduleCorrection();
    });
}

void WindowPlacement::syncScreens() {
    const auto screens = QApplication::screens();
    const QSet<QScreen *> currentScreens(screens.cbegin(), screens.cend());
    const auto connectedScreens = m_connectedScreens;

    for (auto *screen : connectedScreens) {
        if (currentScreens.contains(screen))
            continue;
        QObject::disconnect(screen, nullptr, this, nullptr);
        m_connectedScreens.remove(screen);
    }
    for (auto *screen : screens)
        connectScreen(screen);
}

void WindowPlacement::scheduleCorrection() {
    m_correctionTimer.start(0);
}

void WindowPlacement::ensureVisible() {
    syncScreens();
    if (m_window.windowStates().testFlag(Qt::WindowMinimized)) {
        return;
    }

    const auto geometry = placementGeometry();
    if (!geometry.isValid())
        return;

    const bool expanded = m_window.windowStates().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen);
    for (auto *screen : QApplication::screens()) {
        // An expanded window is positioned by the window manager. Its restore rectangle can
        // exceed the available area when the screen is smaller than its minimum size.
        if (availableGeometry(screen).contains(geometry) ||
            (expanded && m_window.isVisible() &&
             screen->geometry().intersects(m_window.frameGeometry())))
            return;
    }

    auto *screen = screenForGeometry(geometry);
    const auto available = availableGeometry(screen);
    if (!available.isValid())
        return;

    const auto constrained = constrainedGeometry(geometry, available);
    const auto state = m_window.windowStates();
    const bool wasFullScreen = state.testFlag(Qt::WindowFullScreen);
    const bool wasMaximized = state.testFlag(Qt::WindowMaximized);
    const bool wasVisible = m_window.isVisible();

    if (wasFullScreen || wasMaximized)
        m_window.setWindowStates(state & ~(Qt::WindowFullScreen | Qt::WindowMaximized));
    m_window.setGeometry(constrained);

    if (wasVisible && wasFullScreen)
        m_window.showFullScreen();
    else if (wasVisible && wasMaximized)
        m_window.showMaximized();
    else if (wasFullScreen)
        m_window.setWindowStates(m_window.windowStates() | Qt::WindowFullScreen);
    else if (wasMaximized)
        m_window.setWindowStates(m_window.windowStates() | Qt::WindowMaximized);
}

void WindowPlacement::placeDefault(const QSize &preferredSize) {
    auto *screen = QApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QApplication::primaryScreen();

    const auto available = availableGeometry(screen);
    if (!available.isValid()) {
        m_window.resize(preferredSize.isEmpty() ? compactDefaultSize : preferredSize);
        return;
    }

    auto preferred = compactDefaultSize;
    if (!preferredSize.isEmpty()) {
        preferred = preferredSize;
    } else if (available.width() > largeDefaultSize.width() &&
               available.height() > largeDefaultSize.height()) {
        preferred = largeDefaultSize;
    }
    const auto size = preferred.boundedTo(available.size());
    const auto topLeft = available.topLeft() + QPoint((available.width() - size.width()) / 2,
                                                      (available.height() - size.height()) / 2);
    m_window.setGeometry(QRect(topLeft, size));
}

QRect WindowPlacement::placementGeometry() const {
    if (m_window.windowStates().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized)
        && m_normalGeometry.isValid())
        return m_normalGeometry;
    return m_window.geometry();
}

QScreen *WindowPlacement::screenForGeometry(const QRect &geometry) const {
    QScreen *bestScreen = nullptr;
    qint64 bestArea = 0;
    for (auto *screen : QApplication::screens()) {
        const auto area = intersectionArea(geometry, availableGeometry(screen));
        if (area > bestArea) {
            bestArea = area;
            bestScreen = screen;
        }
    }
    if (bestScreen)
        return bestScreen;

    if (auto *screen = QApplication::screenAt(QCursor::pos()))
        return screen;
    return QApplication::primaryScreen();
}

QRect WindowPlacement::constrainedGeometry(const QRect &geometry, const QRect &availableGeometry) {
    const auto size = geometry.size().boundedTo(availableGeometry.size());
    const auto maxLeft = availableGeometry.right() - size.width() + 1;
    const auto maxTop = availableGeometry.bottom() - size.height() + 1;
    const auto left = std::clamp(geometry.left(), availableGeometry.left(), maxLeft);
    const auto top = std::clamp(geometry.top(), availableGeometry.top(), maxTop);
    return {QPoint(left, top), size};
}
