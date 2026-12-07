#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Utils/PresentationMarker.h>

#include <lite/GUI/Theme/ThemeManager.h>

#ifdef Q_OS_MAC
#  include <AppKit/AppKit.h>
#  if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140400
#    include <ScreenCaptureKit/ScreenCaptureKit.h>
#  endif

#  include <QWindow>
#  include <QQuickWindow>
#  include <QGuiApplication>
#  include <QImage>
#  include <QPointer>
#  include <QFile>
#  include <QElapsedTimer>

#  include <atomic>
#  include <cmath>
#  include <memory>

namespace {
    bool writePng(const QByteArray &png, const QString &filePath) {
        QFile file(filePath);
        return !png.isEmpty() && file.open(QIODevice::WriteOnly) && file.write(png) == png.size();
    }

#  if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140400
    struct WindowCaptureState {
        std::atomic_bool finished{false};
        std::atomic_bool abandoned{false};
        QByteArray png;
        QString error;
        bool serviceFailure = false;
    };

    QByteArray captureCompositedWindow(NSWindow *window, QString &reason,
                                       bool includeShadow = true, bool matchReference = false) {
        // A failed service must not add a timeout for every gallery item.
        static QString unavailableReason;
        if (!matchReference && !unavailableReason.isEmpty()) {
            reason = unavailableReason;
            return {};
        }
        if (@available(macOS 14.4, *)) {
            const auto state = std::make_shared<WindowCaptureState>();
            const auto windowId = static_cast<CGWindowID>(window.windowNumber);
            // The capture filter can still report an empty content rectangle just after a
            // dialog is shown. Snapshot its actual AppKit frame on the GUI thread.
            const NSSize frameSize = window.frame.size;
            const CGFloat scale = window.backingScaleFactor;
            if (frameSize.width <= 0 || frameSize.height <= 0 || scale <= 0) {
                reason = QStringLiteral("The Cocoa window has no drawable frame");
                return {};
            }
            // Unlike global shareable-content enumeration, this API is limited
            // to our process and does not ask for Screen Recording permission.
            [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler:^(
                                    SCShareableContent *content, NSError *error) {
                @autoreleasepool {
                    if (state->abandoned.load())
                        return;
                    SCWindow *target = nil;
                    for (SCWindow *candidate in content.windows) {
                        if (candidate.windowID == windowId) {
                            target = candidate;
                            break;
                        }
                    }
                    if (error || !target) {
                        // A missing transient window is local to that capture, not
                        // evidence that the service is unavailable for later windows.
                        state->serviceFailure = error != nil;
                        state->error =
                            error ? QString::fromUtf8(error.localizedDescription.UTF8String)
                                  : QStringLiteral("own window not available to ScreenCaptureKit");
                        state->finished.store(true, std::memory_order_release);
                        return;
                    }
                    auto filter = [[[SCContentFilter alloc] initWithDesktopIndependentWindow:target]
                        autorelease];
                    auto config = [[[SCStreamConfiguration alloc] init] autorelease];
                    // Leave space for the compositor's real shadow. This is
                    // capture padding, not a synthesized border or shadow.
                    const double shadowPadding = includeShadow ? 64.0 : 0.0;
                    const auto extent = matchReference ? filter.contentRect.size : frameSize;
                    const auto pixelScale = matchReference ? filter.pointPixelScale : scale;
                    if (extent.width <= 0 || extent.height <= 0 || pixelScale <= 0) {
                        state->error = QStringLiteral("ScreenCaptureKit has no drawable content rectangle");
                        state->finished.store(true, std::memory_order_release);
                        return;
                    }
                    // A newly enumerated filter can still describe the previous size after a resize.
                    // Configuring an output of that size would resample the current window into it.
                    const auto pixels = [pixelScale](CGFloat points) {
                        return std::ceil(points * pixelScale);
                    };
                    if (matchReference && (pixels(extent.width) != pixels(frameSize.width) ||
                                           pixels(extent.height) != pixels(frameSize.height))) {
                        state->error =
                            QStringLiteral("ScreenCaptureKit frame %1x%2 differs from AppKit %3x%4")
                                .arg(extent.width).arg(extent.height)
                                .arg(frameSize.width).arg(frameSize.height);
                        state->finished.store(true, std::memory_order_release);
                        return;
                    }
                    config.width = static_cast<size_t>(pixels(extent.width + 2 * shadowPadding));
                    config.height = static_cast<size_t>(pixels(extent.height + 2 * shadowPadding));
                    const size_t requestedWidth = config.width;
                    const size_t requestedHeight = config.height;
                    config.captureResolution = SCCaptureResolutionBest;
                    config.scalesToFit = NO;
                    config.preservesAspectRatio = YES;
                    config.showsCursor = NO;
                    config.capturesAudio = NO;
                    config.includeChildWindows = NO;
                    config.ignoreShadowsSingleWindow = !includeShadow;
                    if (!includeShadow)
                        config.colorSpaceName = kCGColorSpaceSRGB;
                    config.ignoreGlobalClipSingleWindow = YES;
                    config.shouldBeOpaque = NO;
                    config.backgroundColor = CGColorGetConstantColor(kCGColorClear);
                    [SCScreenshotManager
                        captureImageWithFilter:filter
                                 configuration:config
                             completionHandler:^(CGImageRef image, NSError *captureError) {
                                 @autoreleasepool {
                                     if (state->abandoned.load())
                                         return;
                                     if (image && !captureError && matchReference &&
                                         (CGImageGetWidth(image) != requestedWidth ||
                                          CGImageGetHeight(image) != requestedHeight)) {
                                         state->error = QStringLiteral(
                                             "ScreenCaptureKit returned an unexpected image size");
                                         state->finished.store(true, std::memory_order_release);
                                         return;
                                     }
                                     if (image && !captureError) {
                                         auto rep = [[[NSBitmapImageRep alloc]
                                             initWithCGImage:image] autorelease];
                                         NSData *png =
                                             [rep representationUsingType:NSBitmapImageFileTypePNG
                                                               properties:@{}];
                                         if (png)
                                             state->png =
                                                 QByteArray(static_cast<const char *>(png.bytes),
                                                            static_cast<qsizetype>(png.length));
                                     }
                                     if (state->png.isEmpty())
                                         state->error =
                                             captureError
                                                 ? QString::fromUtf8(
                                                       captureError.localizedDescription.UTF8String)
                                                 : QStringLiteral(
                                                       "ScreenCaptureKit returned no image");
                                     state->finished.store(true, std::memory_order_release);
                                 }
                             }];
                }
            }];

            QElapsedTimer timer;
            timer.start();
            // Do not block the main dispatch queue: native callbacks and drawing
            // may need it. Callbacks retain shared state and may outlive the waiting caller.
            while (!state->finished.load(std::memory_order_acquire) && timer.elapsed() < 3000) {
                @autoreleasepool {
                    [[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode
                                             beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
                }
            }
            if (!state->finished.load(std::memory_order_acquire)) {
                state->abandoned.store(true);
                reason = QStringLiteral("ScreenCaptureKit timed out after 3000 ms");
                if (!matchReference)
                    unavailableReason = reason;
            } else {
                reason = state->error;
                if (!state->png.isEmpty())
                    return state->png;
                if (state->serviceFailure && !matchReference)
                    unavailableReason = reason;
            }
        } else {
            reason = QStringLiteral("own-process capture requires macOS 14.4 or newer");
        }
        return {};
    }
#  endif
}

static QImage captureNativeClient(QWindow &targetWindow, QString &reason) {
#  if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140400
    if (![NSThread isMainThread] || !targetWindow.isTopLevel() || !targetWindow.isVisible() ||
        targetWindow.windowStates().testFlag(Qt::WindowMinimized) ||
        QGuiApplication::platformName() != QStringLiteral("cocoa")) {
        reason = QStringLiteral("Capture requires a visible Cocoa window on the GUI thread");
        return {};
    }
    const QPointer<QWindow> target(&targetWindow);
    const auto id = targetWindow.handle() ? targetWindow.winId() : WId{};
    NSView *view = reinterpret_cast<NSView *>(id);
    NSWindow *window = view.window;
    if (!window) {
        reason = QStringLiteral("The test window has no native view");
        return {};
    }
    const NSRect frame = window.frame;
    const auto clientRect = [view, window] {
        return [window convertRectToScreen:[view convertRect:view.bounds toView:nil]];
    };
    const NSRect client = clientRect();
    const auto scale = window.backingScaleFactor;
    const auto png = captureCompositedWindow(window, reason, false);
    if (png.isEmpty())
        return {};
    const auto image = QImage::fromData(png, "PNG");
    const QRect crop(qRound((NSMinX(client) - NSMinX(frame)) * scale),
                     qRound((NSMaxY(frame) - NSMaxY(client)) * scale),
                     qRound(NSWidth(client) * scale), qRound(NSHeight(client) * scale));
    if (!target || !target->handle() || target->winId() != id || view.window != window ||
        !NSEqualRects(window.frame, frame) || !NSEqualRects(clientRect(), client) ||
        image.size() != QSize(qRound(NSWidth(frame) * scale), qRound(NSHeight(frame) * scale)) ||
        crop.size() != target->size() * target->devicePixelRatio() ||
        !image.rect().contains(crop)) {
        reason = QStringLiteral("The ScreenCaptureKit frame does not match the client geometry");
        return {};
    }
    return image.copy(crop);
#  else
    Q_UNUSED(targetWindow);
    reason = QStringLiteral("Built without own-window ScreenCaptureKit capture");
    return {};
#  endif
}

QImage WindowFrameUtils::capturePresentedClient(QQuickWindow &window, QString &reason) {
    return captureNativeClient(window, reason);
}

// ReSharper disable once CppParameterMayBeConstPtrOrRef
static void applyWindowAppearance(NSWindow *window, bool dark) {
    window.titlebarAppearsTransparent = YES;
    window.appearance =
        [NSAppearance appearanceNamed:(dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua)];
}

void WindowFrameUtils::applyFrameEffects(QWindow &window) {
    if (QGuiApplication::platformName() != QStringLiteral("cocoa") || !window.handle())
        return;
    auto *view = reinterpret_cast<NSView *>(window.winId());
    applyWindowAppearance([view window],
                          ThemeManager::instance()->colorType() != ThemeManager::ThemeColorType::Light);
}

void WindowFrameUtils::mergeTitleBarIntoContent(QWindow &surface) {
    if (QGuiApplication::platformName() != QStringLiteral("cocoa"))
        return;

    auto view = reinterpret_cast<NSView *>(surface.winId());
    auto window = [view window];
    if (!window) {
        qInfo("Title bar merge deferred: the NSView has no NSWindow yet");
        return;
    }

    // Keep FullSizeContentView after the NSView attaches to its native window.
    const auto before = window.styleMask;
    const auto contentBefore = window.contentLayoutRect;
    if (!(before & NSWindowStyleMaskFullSizeContentView))
        window.styleMask = before | NSWindowStyleMaskFullSizeContentView;
    if (!window.titlebarAppearsTransparent)
        window.titlebarAppearsTransparent = YES;
    if (window.titleVisibility != NSWindowTitleHidden)
        window.titleVisibility = NSWindowTitleHidden;
    qInfo(
        "Title bar merge applied: styleMask 0x%lx -> 0x%lx, content layout %.0fx%.0f -> %.0fx%.0f",
        static_cast<unsigned long>(before), static_cast<unsigned long>(window.styleMask),
        contentBefore.size.width, contentBefore.size.height, window.contentLayoutRect.size.width,
        window.contentLayoutRect.size.height);
}

bool WindowFrameUtils::captureChrome(QQuickWindow *target, const std::function<QImage()> &client,
                                     const QString &filePath, QString *captureMethod,
                                     CaptureBounds, const QString &requiredSource) {
    if (captureMethod)
        *captureMethod = QStringLiteral("failed");
    if (!target)
        return false;
    const bool qtClient = requiredSource == QStringLiteral("qt-client-fallback");
    if (qtClient || QGuiApplication::platformName() != QStringLiteral("cocoa")) {
        if (!qtClient && !requiredSource.isEmpty())
            return false;
        const bool saved = client().save(filePath);
        if (saved && captureMethod)
            *captureMethod = QStringLiteral("qt-client-fallback");
        qInfo("Window capture: %s (Qt client area only)", saved ? "qt-client-fallback" : "failed");
        return saved;
    }
    if (![NSThread isMainThread]) {
        qWarning("Window capture requires the GUI thread");
        return false;
    }

    const QPointer<QWindow> live(target);
    const auto nativeId = target->winId();
    auto view = reinterpret_cast<NSView *>(nativeId);
    NSWindow *window = [view window];
    if (!window) {
        qWarning("Chrome capture has no NSWindow");
        return false;
    }
    const auto sameWindow = [&] {
        return live && live->handle() && live->winId() == nativeId && view.window == window;
    };
    QString fallbackReason;
#  if __MAC_OS_X_VERSION_MAX_ALLOWED >= 140400
    const bool requireCompositor = requiredSource == QStringLiteral("screencapturekit-window");
    if (requiredSource.isEmpty() || requireCompositor) {
        const int attempts = requireCompositor ? 3 : 1;
        for (int attempt = 0; attempt < attempts; ++attempt) {
            if (attempt) {
                auto *next = [NSDate dateWithTimeIntervalSinceNow:0.15 * attempt];
                [[NSRunLoop currentRunLoop] runUntilDate:next];
            }
            if (!sameWindow())
                return false;
            const auto frameSize = window.frame.size;
            const auto png = WindowCapture::capturePresentedFrame(*target, [&]() -> QByteArray {
                if (!sameWindow()) {
                    fallbackReason = QStringLiteral("Window changed during ScreenCaptureKit capture");
                    return {};
                }
                return captureCompositedWindow(window, fallbackReason, true, requireCompositor);
            }, fallbackReason);
            if (!sameWindow())
                return false;
            if (!NSEqualSizes(frameSize, window.frame.size)) {
                fallbackReason = QStringLiteral("The window resized during compositor capture");
                continue;
            }
            if (!png.isEmpty()) {
                const bool saved = writePng(png, filePath);
                if (saved && captureMethod)
                    *captureMethod = QStringLiteral("screencapturekit-window");
                qInfo("Window capture: %s", saved ? "screencapturekit-window" : "failed to write PNG");
                return saved;
            }
        }
    }
#  else
    fallbackReason = QStringLiteral("built without the macOS 14.4 capture API");
#  endif
    if (!requiredSource.isEmpty() && requiredSource != QStringLiteral("appkit-frame-fallback")) {
        qWarning("Required capture source %s unavailable: %s", qPrintable(requiredSource),
                 qPrintable(fallbackReason));
        return false;
    }
    qWarning(
        "Window capture fallback: %s; AppKit frame cache has no compositor shadow/corner guarantee",
        qPrintable(fallbackReason));
    // AppKit includes native title-bar views, but cannot reproduce the window
    // server's shadows and corner mask. Never label this as a system capture.
    NSView *frameView = [[window contentView] superview];
    if (!frameView) {
        qWarning("Chrome capture has no AppKit frame view");
        return false;
    }

    const NSRect bounds = frameView.bounds;
    const NSRect clientRect = [view convertRect:view.bounds toView:frameView];
    const auto topInset = frameView.isFlipped ? NSMinY(clientRect) - NSMinY(bounds)
                                              : NSMaxY(bounds) - NSMaxY(clientRect);
    qInfo("Chrome native geometry: frame %.0fx%.0f, Qt view %.0fx%.0f, top inset %.0f, "
          "view safe-area top %.0f, screen safe-area top %.0f, styleMask 0x%lx",
          bounds.size.width, bounds.size.height, clientRect.size.width, clientRect.size.height,
          topInset, view.safeAreaInsets.top, window.screen.safeAreaInsets.top,
          static_cast<unsigned long>(window.styleMask));
    QString cacheError;
    const auto bytes = WindowCapture::capturePresentedFrame(*target, [&]() -> QByteArray {
        @autoreleasepool {
            if (!sameWindow() || [[window contentView] superview] != frameView ||
                !NSEqualRects(frameView.bounds, bounds)) {
                cacheError = QStringLiteral("Window changed during AppKit frame capture");
                return {};
            }
            NSBitmapImageRep *rep = [frameView bitmapImageRepForCachingDisplayInRect:bounds];
            if (!rep) {
                cacheError = QStringLiteral("Could not allocate an AppKit frame bitmap");
                return {};
            }
            [frameView cacheDisplayInRect:bounds toBitmapImageRep:rep];
            NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            if (!png) {
                cacheError = QStringLiteral("Could not encode the AppKit frame bitmap");
                return {};
            }
            return QByteArray(static_cast<const char *>(png.bytes),
                              static_cast<qsizetype>(png.length));
        }
    }, cacheError);
    if (bytes.isEmpty()) {
        qWarning("AppKit frame capture failed: %s", qPrintable(cacheError));
        return false;
    }
    const bool saved = writePng(bytes, filePath);
    if (saved && captureMethod)
        *captureMethod = QStringLiteral("appkit-frame-fallback");
    qInfo("Window capture: %s", saved ? "appkit-frame-fallback" : "failed to write PNG");
    return saved;
}

#endif
