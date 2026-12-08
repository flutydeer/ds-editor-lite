#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <QPointer>
#include <QQuickWindow>

bool WindowFrameUtils::captureWindowChrome(QQuickWindow &window, const QString &filePath,
                                           QString *captureMethod, CaptureBounds bounds,
                                           const QString &requiredSource) {
    const QPointer<QQuickWindow> target(&window);
    return captureChrome(&window, [target] { return target ? target->grabWindow() : QImage(); },
                         filePath, captureMethod, bounds, requiredSource);
}

// Windows and X11 share the isolated-CI desktop capture path. macOS has its own
// target-window-only ScreenCaptureKit implementation and never enters this path.
#if !defined(Q_OS_MAC)

#  include <QGuiApplication>
#  include <QScreen>
#  include <QWindow>
#  include <QPainter>
#  include <QEventLoop>
#  include <QTimer>
#  include <QThread>
#  include <QScopeGuard>
#  include <QImage>
#  include <QLibrary>
#  include <QDebug>

#  if defined(Q_OS_WIN)
#    include <Windows.h>
#    include <dwmapi.h>
#    include <cstring>
#  endif

#  if defined(Q_OS_LINUX) && __has_include(<X11/Xlib.h>)
#    include <X11/Xlib.h>
#    define LITE_HAS_X11_CAPTURE 1
#  endif

namespace {
#  if defined(Q_OS_WIN)
    QRect visibleWindowsFrame(HWND hwnd) {
        RECT frame{};
        if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
            return {};
        return QRect(frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top);
    }

    QPixmap capturePrintedWindow(QWindow *window, const std::function<QImage()> &clientImage,
                                 QString &reason) {
        if (!window->isTopLevel() || !window->isVisible() ||
            window->windowState() == Qt::WindowMinimized) {
            reason = QStringLiteral("PrintWindow requires a visible top-level window");
            return {};
        }
        const auto hwnd = reinterpret_cast<HWND>(window->winId());
        DWORD processId = 0;
        const auto threadId = GetWindowThreadProcessId(hwnd, &processId);
        if (processId != GetCurrentProcessId() || threadId != GetCurrentThreadId()) {
            reason = QStringLiteral("PrintWindow target is not owned by this GUI thread");
            return {};
        }
        // GetWindowRect can be DPI-virtualized, whereas DWM frame bounds are
        // physical pixels. Do not combine them unless this thread is PM-aware.
        if (GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext()) !=
            DPI_AWARENESS_PER_MONITOR_AWARE) {
            reason = QStringLiteral("PrintWindow requires per-monitor DPI awareness");
            return {};
        }
        RECT frame{};
        RECT client{};
        POINT clientOrigin{};
        if (!GetWindowRect(hwnd, &frame) || !GetClientRect(hwnd, &client) ||
            !ClientToScreen(hwnd, &clientOrigin)) {
            reason = QStringLiteral("cannot query native PrintWindow geometry");
            return {};
        }
        const int width = frame.right - frame.left;
        const int height = frame.bottom - frame.top;
        if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
            static_cast<qint64>(width) * height > 64 * 1024 * 1024) {
            reason = QStringLiteral("PrintWindow dimensions are invalid or too large");
            return {};
        }
        // WM_PRINT may report success while returning stale or clipped Qt
        // backing-store content after a resize. Render the complete Qt client
        // independently, including any app-drawn title bar and close button.
        const QPointer<QWindow> target(window);
        auto qtClient = clientImage();
        const auto geometryMatches = [&] {
            RECT currentFrame{}, currentClient{};
            POINT currentOrigin{};
            return target && target->handle() && target->winId() == reinterpret_cast<WId>(hwnd) &&
                   GetWindowRect(hwnd, &currentFrame) && GetClientRect(hwnd, &currentClient) &&
                   ClientToScreen(hwnd, &currentOrigin) && EqualRect(&frame, &currentFrame) &&
                   EqualRect(&client, &currentClient) && currentOrigin.x == clientOrigin.x &&
                   currentOrigin.y == clientOrigin.y;
        };
        if (qtClient.isNull() ||
            qtClient.size() != QSize(client.right - client.left, client.bottom - client.top) ||
            !geometryMatches()) {
            reason = QStringLiteral("PrintWindow/Qt client dimensions or native geometry changed");
            return {};
        }
        // An opaque native DIB cannot accurately preserve a translucent Qt
        // client. Refuse that case instead of inventing its desktop background.
        if (qtClient.hasAlphaChannel()) {
            for (int y = 0; y < qtClient.height(); ++y) {
                for (int x = 0; x < qtClient.width(); ++x) {
                    if (qAlpha(qtClient.pixel(x, y)) != 255) {
                        reason =
                            QStringLiteral("PrintWindow/Qt composition requires an opaque client");
                        return {};
                    }
                }
            }
        }
        qtClient = qtClient.convertToFormat(QImage::Format_RGB32);
        HDC windowDc = GetDC(hwnd);
        if (!windowDc) {
            reason = QStringLiteral("cannot acquire window drawing context");
            return {};
        }
        const auto releaseDc = qScopeGuard([&] { ReleaseDC(hwnd, windowDc); });
        HDC memoryDc = CreateCompatibleDC(windowDc);
        if (!memoryDc) {
            reason = QStringLiteral("cannot allocate PrintWindow drawing context");
            return {};
        }
        const auto deleteDc = qScopeGuard([&] { DeleteDC(memoryDc); });
        BITMAPINFO bitmapInfo{};
        bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmapInfo.bmiHeader.biWidth = width;
        bitmapInfo.bmiHeader.biHeight = -height;
        bitmapInfo.bmiHeader.biPlanes = 1;
        bitmapInfo.bmiHeader.biBitCount = 32;
        bitmapInfo.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(windowDc, &bitmapInfo, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap || !bits) {
            if (bitmap)
                DeleteObject(bitmap);
            reason = QStringLiteral("cannot allocate PrintWindow bitmap");
            return {};
        }
        const auto deleteBitmap = qScopeGuard([&] { DeleteObject(bitmap); });
        HGDIOBJ previous = SelectObject(memoryDc, bitmap);
        if (!previous || previous == HGDI_ERROR) {
            reason = QStringLiteral("cannot select PrintWindow bitmap");
            return {};
        }
        const auto restoreBitmap = qScopeGuard([&] { SelectObject(memoryDc, previous); });
        QImage buffer(static_cast<uchar *>(bits), width, height, width * 4, QImage::Format_RGB32);
        constexpr QRgb unpainted = qRgb(255, 0, 255);
        buffer.fill(unpainted);
        // Same-process, same-GUI-thread only: WM_PRINT can dispatch directly.
        // PrintWindow is synchronous; do not move it to a worker and then block
        // the GUI thread waiting for that worker (which would deadlock WM_PRINT).
        constexpr UINT renderFullContent = 0x00000002;
        if (!PrintWindow(hwnd, memoryDc, renderFullContent)) {
            reason = QStringLiteral("PrintWindow failed");
            return {};
        }
        GdiFlush();
        if (!geometryMatches()) {
            reason = QStringLiteral("native geometry changed while PrintWindow was rendering");
            return {};
        }
        const QRect clientPixels(clientOrigin.x - frame.left, clientOrigin.y - frame.top,
                                 client.right - client.left, client.bottom - client.top);
        if (!buffer.rect().contains(clientPixels) || clientPixels.isEmpty()) {
            reason = QStringLiteral("PrintWindow did not contain the complete client rectangle");
            return {};
        }
        // Copy actual Qt pixels 1:1 only inside the Win32 client rectangle.
        // Outside it, keep exclusively the native WM_PRINT output. Do not scale
        // the client, redraw a system caption, or fabricate frame effects.
        for (int y = 0; y < qtClient.height(); ++y) {
            std::memcpy(buffer.scanLine(clientPixels.y() + y) + clientPixels.x() * 4,
                        qtClient.constScanLine(y), static_cast<size_t>(qtClient.width()) * 4);
        }
        int black = 0, missing = 0, count = 0;
        for (int y = clientPixels.top(); y <= clientPixels.bottom();
             y += qMax(1, clientPixels.height() / 64)) {
            for (int x = clientPixels.left(); x <= clientPixels.right();
                 x += qMax(1, clientPixels.width() / 64)) {
                const auto pixel = buffer.pixel(x, y);
                black += qRed(pixel) <= 2 && qGreen(pixel) <= 2 && qBlue(pixel) <= 2;
                missing += (pixel & 0x00ffffff) == (unpainted & 0x00ffffff);
                ++count;
            }
        }
        if (black * 100 >= count * 99 || missing) {
            reason = QStringLiteral("PrintWindow rejected: black or unpainted client pixels");
            return {};
        }
        QRect crop = buffer.rect();
        const auto visiblePixels = visibleWindowsFrame(hwnd).translated(-frame.left, -frame.top);
        if (!visiblePixels.isEmpty() && crop.contains(visiblePixels) &&
            visiblePixels.contains(clientPixels))
            crop = visiblePixels;
        // A genuine native caption lies above the Win32 client. Its wide black
        // stripe cannot be repaired with a Qt grab. Reject that failure while
        // leaving ordinary one-pixel dark borders alone. App-drawn captions are
        // already inside clientPixels and were captured with the Qt client.
        const int captionTop = crop.top() + 2;
        const int captionBottom = clientPixels.top() - 3;
        if (captionBottom - captionTop + 1 >= 8) {
            int blackRun = 0;
            for (int x = crop.left() + 2; x <= crop.right() - 2; ++x) {
                int blackPixels = 0;
                for (int y = captionTop; y <= captionBottom; ++y) {
                    const auto pixel = buffer.pixel(x, y);
                    blackPixels += qRed(pixel) <= 2 && qGreen(pixel) <= 2 && qBlue(pixel) <= 2;
                }
                blackRun =
                    blackPixels * 100 >= (captionBottom - captionTop + 1) * 90 ? blackRun + 1 : 0;
                if (blackRun >= qMax(32, crop.width() / 8)) {
                    reason =
                        QStringLiteral("PrintWindow rejected: incomplete black native caption");
                    return {};
                }
            }
        }
        auto image = buffer.copy(crop);
        // The native frame must have painted too. Do not export the diagnostic
        // initialization color as a fabricated border when WM_PRINT omits it.
        for (int y = 0; y < image.height(); ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                if ((line[x] & 0x00ffffff) == (unpainted & 0x00ffffff)) {
                    reason = QStringLiteral(
                        "PrintWindow rejected: native frame contains unpainted pixels");
                    return {};
                }
            }
        }
        image.setDevicePixelRatio(window->devicePixelRatio());
        qInfo("PrintWindow + Qt capture: native frame %dx%d, client (%d,%d %dx%d), "
              "Qt client %dx%d; no DWM shadow/corner guarantee",
              width, height, clientPixels.x(), clientPixels.y(), clientPixels.width(),
              clientPixels.height(), qtClient.width(), qtClient.height());
        return QPixmap::fromImage(image);
    }
#  endif

#  if defined(LITE_HAS_X11_CAPTURE)
    QPixmap captureX11WithoutCompositor(QWindow *window, QString &reason, bool clientOnly) {
        // This deliberately captures the real Openbox frame without shadows.
        // Do not read redirected root contents or retain an overlay fallback.
        if (!window->screen() || QGuiApplication::screens().size() != 1 ||
            window->screen()->geometry().topLeft() != QPoint(0, 0)) {
            reason = QStringLiteral("X11 capture requires one screen at origin (0,0)");
            return {};
        }
        QLibrary xlib(QStringLiteral("X11"), 6);
        const auto openDisplay =
            reinterpret_cast<decltype(&XOpenDisplay)>(xlib.resolve("XOpenDisplay"));
        const auto closeDisplay =
            reinterpret_cast<decltype(&XCloseDisplay)>(xlib.resolve("XCloseDisplay"));
        const auto attributes =
            reinterpret_cast<decltype(&XGetWindowAttributes)>(xlib.resolve("XGetWindowAttributes"));
        const auto screenNumber = reinterpret_cast<decltype(&XScreenNumberOfScreen)>(
            xlib.resolve("XScreenNumberOfScreen"));
        const auto internAtom =
            reinterpret_cast<decltype(&XInternAtom)>(xlib.resolve("XInternAtom"));
        const auto selectionOwner =
            reinterpret_cast<decltype(&XGetSelectionOwner)>(xlib.resolve("XGetSelectionOwner"));
        const auto getProperty =
            reinterpret_cast<decltype(&XGetWindowProperty)>(xlib.resolve("XGetWindowProperty"));
        const auto translateCoordinates = reinterpret_cast<decltype(&XTranslateCoordinates)>(
            xlib.resolve("XTranslateCoordinates"));
        const auto freeProperty = reinterpret_cast<decltype(&XFree)>(xlib.resolve("XFree"));
        if (!openDisplay || !closeDisplay || !attributes || !screenNumber || !internAtom ||
            !selectionOwner || !getProperty || !translateCoordinates || !freeProperty) {
            reason = QStringLiteral("cannot query X11 compositor ownership and frame geometry");
            return {};
        }
        Display *display = openDisplay(nullptr);
        if (!display) {
            reason = QStringLiteral("cannot open the CI X11 display");
            return {};
        }
        const auto close = qScopeGuard([&] { closeDisplay(display); });
        XWindowAttributes info{};
        if (!attributes(display, static_cast<Window>(window->winId()), &info)) {
            reason = QStringLiteral("cannot query the X11 target window");
            return {};
        }
        const auto selection =
            QByteArray("_NET_WM_CM_S") + QByteArray::number(screenNumber(info.screen));
        const auto atom = internAtom(display, selection.constData(), True);
        if (atom && selectionOwner(display, atom)) {
            reason = QStringLiteral("X11 frame capture requires a desktop without a compositor");
            return {};
        }
        QPointer<QWindow> target(window);
        const auto nativeId = window->winId();
        const auto rootId = info.root;
        struct NativeGeometry {
            QRect client;
            QMargins margins;
            bool operator==(const NativeGeometry &) const = default;
        };
        const auto nativeGeometry = [&]() -> NativeGeometry {
            XWindowAttributes nativeInfo{};
            if (!attributes(display, static_cast<Window>(nativeId), &nativeInfo) ||
                nativeInfo.root != rootId || nativeInfo.map_state != IsViewable)
                return {};
            const auto property = internAtom(display, "_NET_FRAME_EXTENTS", True);
            const auto cardinal = internAtom(display, "CARDINAL", True);
            if (!property || !cardinal)
                return {};
            Atom actualType{};
            int format = 0;
            unsigned long length = 0, remaining = 0;
            unsigned char *bytes = nullptr;
            const auto release = qScopeGuard([&] {
                if (bytes)
                    freeProperty(bytes);
            });
            if (getProperty(display, static_cast<Window>(nativeId), property, 0, 4, False, cardinal,
                            &actualType, &format, &length, &remaining, &bytes) != Success ||
                actualType != cardinal || format != 32 || length != 4 || remaining || !bytes)
                return {};
            const auto *extents = reinterpret_cast<const unsigned long *>(bytes);
            for (int i = 0; i < 4; ++i) {
                if (extents[i] > 256)
                    return {};
            }
            int x = 0, y = 0;
            Window child{};
            if (!translateCoordinates(display, static_cast<Window>(nativeId), rootId, 0, 0, &x, &y,
                                      &child))
                return {};
            return {{x, y, nativeInfo.width, nativeInfo.height},
                    {int(extents[0]), int(extents[2]), int(extents[1]), int(extents[3])}};
        };
        const auto clientMatchesQt = [&](const QRect &client) {
            if (!target->screen())
                return false;
            const auto scale = target->screen()->devicePixelRatio();
            return client.size() == target->size() * scale &&
                   QPoint(qRound(client.x() / scale), qRound(client.y() / scale)) ==
                       target->mapToGlobal(QPoint());
        };
        auto geometry = nativeGeometry();
        window->raise();
        int stableObservations = 0;
        // Qt can receive an older ConfigureNotify after the window manager has
        // already applied the final placement. Observe the physical frame and
        // client for two stable intervals while Qt processes its notifications.
        for (int attempt = 0; attempt < 3; ++attempt) {
            QEventLoop settle;
            QTimer::singleShot(250, &settle, &QEventLoop::quit);
            settle.exec(QEventLoop::ExcludeUserInputEvents);
            if (!target || !target->isVisible() || target->windowState() == Qt::WindowMinimized ||
                !target->handle() || target->winId() != nativeId) {
                reason = QStringLiteral("X11 capture target disappeared or changed native window");
                return {};
            }
            const auto current = nativeGeometry();
            stableObservations =
                !current.client.isEmpty() && current == geometry ? stableObservations + 1 : 0;
            geometry = current;
            if (stableObservations >= 2 && clientMatchesQt(geometry.client))
                break;
        }
        if (stableObservations < 2) {
            reason = QStringLiteral("X11 capture target geometry did not stabilize within 750 ms");
            return {};
        }
        auto *screen = target->screen();
        if (!screen || QGuiApplication::screens().size() != 1 ||
            screen->geometry().topLeft() != QPoint(0, 0)) {
            reason = QStringLiteral("X11 capture requires one screen at origin (0,0)");
            return {};
        }
        const auto scale = screen->devicePixelRatio();
        XWindowAttributes root{};
        if (!attributes(display, rootId, &root) ||
            root.width != qRound(screen->geometry().width() * scale) ||
            root.height != qRound(screen->geometry().height() * scale) ||
            !clientMatchesQt(geometry.client)) {
            reason = QStringLiteral("stable X11 target/screen geometry does not match Qt");
            return {};
        }
        const QRect clientRect(target->mapToGlobal(QPoint()), target->size());
        const auto margins = geometry.margins;
        const auto captureRect =
            clientRect.adjusted(-qRound(margins.left() / scale), -qRound(margins.top() / scale),
                                qRound(margins.right() / scale), qRound(margins.bottom() / scale));
        if (captureRect.isEmpty() || !screen->geometry().contains(captureRect)) {
            reason = QStringLiteral("stable X11 frame is outside the supported single screen");
            return {};
        }
        // Probe the target client, not WM-owned decorations, for occlusion.
        // In the isolated CI display this also detects raised fixture windows.
        const QPoint center = clientRect.center();
        const QPoint probes[] = {
            clientRect.topLeft(),
            clientRect.topRight(),
            clientRect.bottomLeft(),
            clientRect.bottomRight(),
            center,
            {center.x(),         clientRect.top()   },
            {center.x(),         clientRect.bottom()},
            {clientRect.left(),  center.y()         },
            {clientRect.right(), center.y()         }
        };
        for (const auto &point : probes) {
            if (QGuiApplication::topLevelAt(point) != target) {
                reason = QStringLiteral("X11 target client is obscured at (%1,%2)")
                             .arg(point.x())
                             .arg(point.y());
                return {};
            }
        }
        const auto currentAtom = internAtom(display, selection.constData(), True);
        if (currentAtom && selectionOwner(display, currentAtom)) {
            reason = QStringLiteral("X11 compositor started during capture setup");
            return {};
        }
        const QPixmap capture = target->screen()->grabWindow(
            0, captureRect.x(), captureRect.y(), captureRect.width(), captureRect.height());
        if (!target || nativeGeometry() != geometry || !clientMatchesQt(geometry.client)) {
            reason = QStringLiteral("X11 native frame geometry changed during capture");
            return {};
        }
        const auto image = capture.toImage();
        const auto offset = clientRect.topLeft() - captureRect.topLeft();
        const QRect client(qRound(offset.x() * scale), qRound(offset.y() * scale),
                           qRound(target->width() * scale), qRound(target->height() * scale));
        if (image.isNull() || !image.rect().contains(client) || client.isEmpty()) {
            reason = QStringLiteral("X11 frame capture returned no complete client image");
            return {};
        }
        if (clientOnly)
            return capture.copy(client);
        // Retain the regression guard for the observed black-window failure,
        // excluding all window-manager decorations from the sampled rectangle.
        int black = 0, count = 0;
        for (int row = client.top(); row <= client.bottom(); row += qMax(1, client.height() / 64)) {
            for (int column = client.left(); column <= client.right();
                 column += qMax(1, client.width() / 64)) {
                const auto pixel = image.pixel(column, row);
                black += qRed(pixel) <= 2 && qGreen(pixel) <= 2 && qBlue(pixel) <= 2;
                ++count;
            }
        }
        if (black * 100 >= count * 99) {
            reason = QStringLiteral("X11 frame capture rejected: at least 99% of sampled client "
                                    "pixels are black (RGB <= 2)");
            return {};
        }
        qInfo("X11 frame capture: native frame %dx%d, client %dx%d; no compositor or synthetic "
              "shadows/corners",
              captureRect.width(), captureRect.height(), target->width(), target->height());
        return capture;
    }
#  endif

    QPixmap captureDesktopWindow(QWindow *window, WindowFrameUtils::CaptureBounds bounds,
                                 QString &reason, bool clientOnly = false) {
        // Root capture can contain overlapping windows. It is deliberately
        // opt-in for the isolated screenshot CI process, never a local default.
        if (qEnvironmentVariable("LITE_SCREENSHOT_DESKTOP_CAPTURE") != QStringLiteral("1")) {
            reason = QStringLiteral("isolated desktop capture is not enabled");
            return {};
        }
        const auto platform = QGuiApplication::platformName();
        if (platform != QStringLiteral("windows") && platform != QStringLiteral("xcb")) {
            reason =
                QStringLiteral("desktop capture requires Windows or X11, not %1").arg(platform);
            return {};
        }
        if (!window->isTopLevel() || !window->isVisible() ||
            window->windowState() == Qt::WindowMinimized) {
            reason = QStringLiteral("target is not a visible top-level window");
            return {};
        }
        auto *screen = window->screen();
        const int shadowMargin = platform == QStringLiteral("xcb") ? 0 : 40;
        if (!screen) {
            reason = QStringLiteral("target has no screen");
            return {};
        }
        QPointer<QWindow> target(window);
        const QPoint originalPosition = window->framePosition();
        bool moved = false;
        const auto restorePosition = qScopeGuard([&] {
            if (moved && target)
                target->setFramePosition(originalPosition);
        });
        const auto available = screen->availableGeometry();
        const bool cropWindow =
            platform == QStringLiteral("windows") &&
            (clientOnly || bounds == WindowFrameUtils::CaptureBounds::WindowsVisibleFrame);
        const QMargins padding(shadowMargin, shadowMargin, shadowMargin, shadowMargin);
        // A frame or client crop needs the entire client on screen. Its surrounding
        // desktop pixels are discarded, so they need not fit in the work area.
        const QRect required = cropWindow ? window->geometry() : window->frameGeometry() + padding;
        if (required.width() > available.width() || required.height() > available.height()) {
            reason = QStringLiteral("required capture area (%1x%2) exceeds available screen (%3x%4)")
                         .arg(required.width()).arg(required.height())
                         .arg(available.width()).arg(available.height());
            return {};
        }
        if (!available.contains(required)) {
            const auto delta = available.center() - required.center();
            window->setFramePosition(originalPosition + delta);
            moved = true;
        }
        const auto targetFrame = window->frameGeometry();
        const auto padded = targetFrame + padding;
        const auto captureRect = cropWindow ? padded.intersected(available) : padded;
        if (captureRect.isEmpty() || !screen->geometry().contains(captureRect)) {
            reason = QStringLiteral("window manager did not place target within the screen");
            return {};
        }
        if (platform == QStringLiteral("xcb")) {
#  if defined(LITE_HAS_X11_CAPTURE)
            return captureX11WithoutCompositor(target, reason, clientOnly);
#  else
            reason = QStringLiteral("built without X11 capture headers");
            return {};
#  endif
        }
        QQuickWindow backdrop;
        // Cover the complete capture rectangle so neither the host nor other
        // fixtures appear through the target's actual corner mask and shadow.
        // Avoid a screen-sized window: some WMs give fullscreen windows a
        // separate stacking layer above the dialog we want to capture.
        backdrop.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus |
                          Qt::NoDropShadowWindowHint);
        backdrop.setProperty("_q_showWithoutActivating", true);
        backdrop.setColor(qEnvironmentVariable("LITE_CAPTURE_THEME") == QStringLiteral("light")
                             ? QColor(244, 244, 244)
                             : QColor(30, 30, 30));
        // Raising an owned dialog can also raise its owner. Keep the backdrop above
        // that owner and below the dialog so the shadow has a uniform background.
        backdrop.setTransientParent(window->transientParent());
        backdrop.setScreen(screen);
        backdrop.setGeometry(captureRect);
        backdrop.show();
        backdrop.raise();
        window->raise();
        // Do not activate either window: native dialog focus remains unchanged.
        // Allow the real window manager/compositor to finish painting, bounded
        // independently of screenshot service availability.
        QEventLoop settle;
        QTimer::singleShot(250, &settle, &QEventLoop::quit);
        settle.exec(QEventLoop::ExcludeUserInputEvents);
        if (!target || !target->isVisible() || target->frameGeometry() != targetFrame) {
            reason = QStringLiteral("target disappeared or moved during capture setup");
            return {};
        }

        // Refuse an obviously obscured or badly stacked scene before reading
        // screen pixels. These checks supplement, not replace, CI isolation.
        const QPoint center = captureRect.center();
        const QPoint probes[] = {
            captureRect.topLeft(),
            captureRect.topRight(),
            captureRect.bottomLeft(),
            captureRect.bottomRight(),
            {center.x(),          captureRect.top()   },
            {center.x(),          captureRect.bottom()},
            {captureRect.left(),  center.y()          },
            {captureRect.right(), center.y()          }
        };
        for (const auto &point : probes) {
            auto *hit = QGuiApplication::topLevelAt(point);
            const bool targetAtDesktopEdge = captureRect != padded && hit == target;
            if (hit != &backdrop && !targetAtDesktopEdge) {
                reason = QStringLiteral("capture backdrop is obscured or incorrectly stacked at "
                                        "(%1,%2): hit %3, backdrop geometry (%4,%5 %6x%7)")
                             .arg(point.x())
                             .arg(point.y())
                             .arg(hit ? hit->title() : QStringLiteral("non-Qt window"))
                             .arg(backdrop.x())
                             .arg(backdrop.y())
                             .arg(backdrop.width())
                             .arg(backdrop.height());
                return {};
            }
        }
        if (QGuiApplication::topLevelAt(center) != target) {
            reason = QStringLiteral("target window is obscured");
            return {};
        }

        // Windows QScreen root coordinates are screen-relative logical pixels.
        // Qt supplies the matching device-pixel-ratio image.
        const QPoint origin = captureRect.topLeft() - screen->geometry().topLeft();
        const auto image = screen->grabWindow(0, origin.x(), origin.y(), captureRect.width(),
                                              captureRect.height());
        if (image.isNull()) {
            reason = QStringLiteral("desktop pixel capture returned no image");
            return {};
        }
#  if defined(Q_OS_WIN)
        if (clientOnly || bounds == WindowFrameUtils::CaptureBounds::WindowsVisibleFrame) {
            const auto hwnd = reinterpret_cast<HWND>(target->winId());
            const auto frame = visibleWindowsFrame(hwnd);
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (frame.isEmpty() ||
                !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL), &monitor)) {
                reason = QStringLiteral("visible Windows frame geometry is unavailable");
                return {};
            }
            // DWM's bounds and the captured bitmap use physical pixels. QScreen
            // scales its screen-relative logical origin before reading the desktop.
            const auto desktopOrigin = QPoint(monitor.rcMonitor.left, monitor.rcMonitor.top) +
                                       origin * image.devicePixelRatio();
            RECT client{};
            POINT clientOrigin{};
            if (!GetClientRect(hwnd, &client) || !ClientToScreen(hwnd, &clientOrigin)) {
                reason = QStringLiteral("Windows client geometry is unavailable");
                return {};
            }
            const QRect clientPixels(QPoint(clientOrigin.x, clientOrigin.y) - desktopOrigin,
                                     QSize(client.right - client.left, client.bottom - client.top));
            const QRect nativeFrame = frame.translated(-desktopOrigin);
            // DWM can extend a native border beyond a client that fills the screen.
            const QRect crop = (clientOnly ? clientPixels : nativeFrame).intersected(image.rect());
            if (clientPixels.size() != window->size() * image.devicePixelRatio() ||
                !crop.contains(clientPixels)) {
                reason = QStringLiteral("desktop capture does not contain the complete Windows client");
                return {};
            }
            if (!clientOnly && crop != nativeFrame)
                qInfo() << "Windows frame clipped at the desktop edge:" << nativeFrame
                        << "visible" << crop << "client" << clientPixels;
            qInfo("Windows desktop frame: (%d,%d %dx%d) within %dx%d capture", crop.x(), crop.y(),
                  crop.width(), crop.height(), image.width(), image.height());
            return image.copy(crop);
        }
#  endif
        return image;
    }
}

QImage WindowFrameUtils::capturePresentedClient(QQuickWindow &window, QString &reason) {
    if (!qApp || QThread::currentThread() != qApp->thread()) {
        reason = QStringLiteral("Window capture requires a window on the GUI thread");
        return {};
    }
    return captureDesktopWindow(&window, CaptureBounds::Default, reason, true).toImage();
}

bool WindowFrameUtils::captureChrome(QQuickWindow *window, const std::function<QImage()> &client,
                                    const QString &filePath, QString *captureMethod,
                                    CaptureBounds bounds, const QString &requiredSource) {
    if (captureMethod)
        *captureMethod = QStringLiteral("failed");
    if (!window || !qApp || QThread::currentThread() != qApp->thread()) {
        qWarning("Window capture requires a window on the GUI thread");
        return false;
    }
    QString reason;
    const QPointer<QWindow> target(window);
    const auto desktopMethod = QGuiApplication::platformName() == QStringLiteral("windows")
                                   ? QStringLiteral("windows-desktop-window")
                                   : QStringLiteral("x11-window-without-compositor");
    if (requiredSource.isEmpty() || requiredSource == desktopMethod) {
        const auto desktopImage = captureDesktopWindow(window, bounds, reason);
        if (!desktopImage.isNull()) {
            const bool saved = desktopImage.save(filePath);
            if (saved && captureMethod)
                *captureMethod = desktopMethod;
            qInfo("Window capture: %s (actual desktop pixels, available system effects only)",
                  saved ? qPrintable(desktopMethod) : "failed to write PNG");
            return saved;
        }
        qWarning("Desktop capture unavailable: %s", qPrintable(reason));
    }
#  if defined(Q_OS_WIN)
    const auto printMethod = QStringLiteral("windows-printwindow-frame-qt-client");
    if (target && QGuiApplication::platformName() == QStringLiteral("windows") &&
        (requiredSource == printMethod ||
         (requiredSource.isEmpty() &&
          qEnvironmentVariable("LITE_SCREENSHOT_DESKTOP_CAPTURE") == QStringLiteral("1")))) {
        const auto printedImage = capturePrintedWindow(target, client, reason);
        if (!printedImage.isNull()) {
            const bool saved = printedImage.save(filePath);
            if (saved && captureMethod)
                *captureMethod = printMethod;
            qInfo("Window capture: %s",
                  saved ? "windows-printwindow-frame-qt-client" : "failed to write PNG");
            return saved;
        }
        qWarning("PrintWindow capture fallback: %s", qPrintable(reason));
    }
#  endif
    if (!requiredSource.isEmpty() && requiredSource != QStringLiteral("qt-client-fallback")) {
        qWarning("Required capture source %s unavailable: %s", qPrintable(requiredSource),
                 qPrintable(reason));
        return false;
    }
    const bool saved = target && client().save(filePath);
    if (captureMethod)
        *captureMethod = saved ? QStringLiteral("qt-client-fallback") : QStringLiteral("failed");
    qInfo("Window capture: %s (Qt client area only)", saved ? "qt-client-fallback" : "failed");
    return saved;
}

#endif
