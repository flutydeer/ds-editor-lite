#include "WindowPlacement.h"

#include <QGuiApplication>
#include <QCursor>
#include <QEvent>
#include <QScreen>
#include <QDataStream>
#include <QIODevice>
#include <QWindow>
#include <QWindowStateChangeEvent>
#ifdef Q_OS_WIN
#  include <qt_windows.h>
#endif

#include <algorithm>
#include <utility>

namespace {
    constexpr QSize largeDefaultSize{1536, 816};
    constexpr QSize compactDefaultSize{1366, 768};
    // QWidget's saved geometry stream is part of the existing preferences format.
    constexpr quint32 geometryMagic = 0x01D9D0CB;
    constexpr quint16 geometryVersion = 3;

    bool isNormalWindow(const QWindow &window) {
        if (window.windowStates() != Qt::WindowNoState)
            return false;
#ifdef Q_OS_WIN
        // A native maximize can deliver the expanded client rectangle before
        // Qt receives WindowStateChange. Preserve the last normal rectangle.
        if (window.handle() && QGuiApplication::platformName() == QStringLiteral("windows")) {
            const auto handle = reinterpret_cast<HWND>(window.winId());
            return !IsZoomed(handle) && !IsIconic(handle);
        }
#endif
        return true;
    }

    QRect availableGeometry(const QScreen *screen) {
        if (!screen)
            return {};
        const auto available = screen->availableGeometry();
        return available.isValid() ? available : screen->geometry();
    }

    enum class Visibility { Outside, Partial, Inside };

    Visibility visibility(const QRect &geometry, int caption) {
        auto result = Visibility::Outside;
        for (const auto *screen : QGuiApplication::screens()) {
            const auto area = availableGeometry(screen).adjusted(0, caption, 0, 0);
            if (area.contains(geometry))
                return Visibility::Inside;
            if (area.intersects(geometry))
                result = Visibility::Partial;
        }
        return result;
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
        m_workAreas.remove(screen);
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
    if (!restoreGeometry(geometry)) {
        placeDefault(preferredSize);
        m_normalGeometry = m_window.geometry();
    }
    scheduleCorrection();
    ensureVisible();
}

bool WindowPlacement::restoreGeometry(const QByteArray &geometry) {
    QDataStream stream(geometry);
    stream.setVersion(QDataStream::Qt_4_0);
    quint32 magic = 0;
    quint16 major = 0, minor = 0;
    stream >> magic >> major >> minor;
    if (magic != geometryMagic || major < 1 || major > geometryVersion)
        return false;

    QRect frame, normal, client;
    qint32 screenIndex = -1, screenWidth = 0;
    quint8 maximized = 0, fullScreen = 0;
    stream >> frame >> normal >> screenIndex >> maximized >> fullScreen;
    if (major >= 2)
        stream >> screenWidth;
    if (major >= 3)
        stream >> client;
    QRect target = !maximized && !fullScreen && client.isValid() ? client : normal;
    if (stream.status() != QDataStream::Ok || !target.isValid())
        return false;

    auto *screen = QGuiApplication::screens().value(screenIndex, nullptr);
    if (!screen)
        screen = screenForGeometry(target);
    if (!screen)
        return false;
    const qreal width = screen->geometry().width();
    if (screenWidth > 0 && (screenWidth < width * 0.8 || screenWidth > width * 1.25))
        return false;
    const QRect available = availableGeometry(screen);
    // Only use the saved caption height for a system frame with unknown margins.
    int captionHeight = m_window.frameMargins().top();
    if (captionHeight <= 0 &&
        !m_window.flags().testAnyFlags(Qt::FramelessWindowHint | Qt::ExpandedClientAreaHint) &&
        frame.isValid() && client.isValid() && frame.contains(client))
        captionHeight = client.top() - frame.top();
    const QRect clientArea = available.adjusted(0, qMax(0, captionHeight), 0, 0);
    // Keep a window restored to normal distinct from a maximized one.
    if (clientArea.width() > 2 && clientArea.height() > 2) {
        const auto storedSize = target.size();
        if (target.width() >= clientArea.width())
            target.setWidth(clientArea.width() - 2);
        if (target.height() >= clientArea.height())
            target.setHeight(clientArea.height() - 2);
        if (target.size() != storedSize || !clientArea.contains(target)) {
            const int xInset = qMin(1, (clientArea.width() - target.width()) / 2);
            const int yInset = qMin(1, (clientArea.height() - target.height()) / 2);
            target = constrainedGeometry(target, clientArea.adjusted(xInset, yInset,
                                                                     -xInset, -yInset));
        }
    }
    m_normalGeometry = target;
    m_window.setScreen(screen);
    m_window.setGeometry(target);
    // Let the platform remember the normal client rectangle before it expands the window.
    if (maximized || fullScreen)
        m_window.create();
    m_window.setWindowState(fullScreen ? Qt::WindowFullScreen
                                      : maximized ? Qt::WindowMaximized : Qt::WindowNoState);
    return true;
}

QByteArray WindowPlacement::saveGeometry() const {
    QByteArray data;
    QDataStream stream(&data, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_4_0);
    const auto states = m_window.windowStates();
    auto *screen = m_window.screen();
    stream << geometryMagic << geometryVersion << quint16(0) << m_window.frameGeometry()
           << placementGeometry() << qint32(QGuiApplication::screens().indexOf(screen))
           << quint8(states & Qt::WindowMaximized) << quint8(states & Qt::WindowFullScreen)
           << qint32(screen ? screen->geometry().width() : 0) << m_window.geometry();
    return data;
}

bool WindowPlacement::eventFilter(QObject *watched, QEvent *event) {
    if (watched == &m_window) {
        if ((event->type() == QEvent::Move || event->type() == QEvent::Resize) &&
            isNormalWindow(m_window) && m_window.geometry().isValid())
            m_normalGeometry = m_window.geometry();
        if (event->type() == QEvent::WindowStateChange &&
            m_window.windowStates().testFlag(Qt::WindowMinimized)) {
            const auto previous = static_cast<QWindowStateChangeEvent *>(event)->oldState();
            if (!previous.testFlag(Qt::WindowMinimized)) {
                const bool normal =
                    !previous.testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen);
                const int caption = qMax(0, m_window.frameMargins().top());
                m_beforeMinimize =
                    normal && visibility(m_normalGeometry, caption) == Visibility::Partial
                        ? m_normalGeometry
                        : QRect{};
            }
            m_correctionTimer.stop();
        } else if (event->type() == QEvent::Show || event->type() == QEvent::WindowStateChange) {
            // Cocoa can move the client after reporting the normal state. Keep the
            // saved rectangle until the first update, after native exposure and moves.
            if (m_beforeMinimize.isValid() && !m_fitPending &&
                m_window.windowStates() == Qt::WindowNoState) {
                m_window.requestUpdate();
            } else {
                m_correctionTimer.start(0);
            }
        } else if (event->type() == QEvent::UpdateRequest && m_beforeMinimize.isValid() &&
                   m_window.windowStates() == Qt::WindowNoState && !m_correctionTimer.isActive()) {
            m_correctionTimer.start(0);
        }
    }
    return QObject::eventFilter(watched, event);
}

void WindowPlacement::connectScreen(QScreen *screen) {
    if (!screen || m_workAreas.contains(screen))
        return;

    m_workAreas.insert(screen, availableGeometry(screen));
    connect(screen, &QScreen::geometryChanged, this, [this] { scheduleCorrection(); });
    connect(screen, &QScreen::availableGeometryChanged, this, [this] {
        // The Dock can resize while a window is minimized. A pending restore
        // compares the final work areas after the window has been exposed.
        if (!m_beforeMinimize.isValid())
            m_correctionTimer.start(0);
    });
    connect(screen, &QObject::destroyed, this, [this, screen] {
        m_workAreas.remove(screen);
        scheduleCorrection();
    });
}

void WindowPlacement::syncScreens() {
    const auto screens = QGuiApplication::screens();
    for (auto *screen : m_workAreas.keys()) {
        if (screens.contains(screen))
            continue;
        QObject::disconnect(screen, nullptr, this, nullptr);
        m_workAreas.remove(screen);
    }
    for (auto *screen : screens)
        connectScreen(screen);
}

void WindowPlacement::scheduleCorrection() {
    m_fitPending = true;
    m_correctionTimer.start(0);
}

void WindowPlacement::ensureVisible() {
    syncScreens();
    if (m_window.windowStates().testFlag(Qt::WindowMinimized))
        return;

    const auto geometry = placementGeometry();
    if (!geometry.isValid())
        return;

    // Fit the window on first display and after work area changes. A normal restore
    // must respect a user's placement across screen edges, including between monitors.
    bool fit = m_fitPending;
    for (auto [screen, previous] : m_workAreas.asKeyValueRange()) {
        const auto current = availableGeometry(screen);
        if (previous != current) {
            previous = current;
            fit = true;
        }
    }
    if (m_window.isVisible())
        m_fitPending = false;
    const bool expanded =
        m_window.windowStates().testAnyFlags(Qt::WindowMaximized | Qt::WindowFullScreen);
    // A newly created native window may only report its frame margins after show.
    const int caption = expanded ? 0 : qMax(0, m_window.frameMargins().top());
    const auto before = std::exchange(m_beforeMinimize, QRect{});
    if (!fit && !expanded && before.isValid() && before != geometry) {
        m_normalGeometry = before;
        m_window.setGeometry(before);
        return;
    }
    const auto current = visibility(geometry, caption);
    if (current == Visibility::Inside || (!fit && current == Visibility::Partial))
        return;
    // Expanded windows can exceed the available area on small screens.
    if (expanded && m_window.isVisible()) {
        for (const auto *screen : QGuiApplication::screens()) {
            if (screen->geometry().intersects(m_window.frameGeometry()))
                return;
        }
    }

    auto *screen = screenForGeometry(geometry);
    const auto available = availableGeometry(screen).adjusted(0, caption, 0, 0);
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
    auto *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();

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
    if (m_normalGeometry.isValid() && !isNormalWindow(m_window))
        return m_normalGeometry;
    return m_window.geometry();
}

QScreen *WindowPlacement::screenForGeometry(const QRect &geometry) const {
    QScreen *bestScreen = nullptr;
    qint64 bestArea = 0;
    for (auto *screen : QGuiApplication::screens()) {
        const auto area = intersectionArea(geometry, availableGeometry(screen));
        if (area > bestArea) {
            bestArea = area;
            bestScreen = screen;
        }
    }
    if (bestScreen)
        return bestScreen;

    if (auto *screen = QGuiApplication::screenAt(QCursor::pos()))
        return screen;
    return QGuiApplication::primaryScreen();
}

QRect WindowPlacement::constrainedGeometry(const QRect &geometry, const QRect &availableGeometry) {
    const auto size = geometry.size().boundedTo(availableGeometry.size());
    const auto maxLeft = availableGeometry.right() - size.width() + 1;
    const auto maxTop = availableGeometry.bottom() - size.height() + 1;
    const auto left = std::clamp(geometry.left(), availableGeometry.left(), maxLeft);
    const auto top = std::clamp(geometry.top(), availableGeometry.top(), maxTop);
    return {QPoint(left, top), size};
}
