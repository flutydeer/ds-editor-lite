#ifndef WINDOWFRAMEUTILS_H
#define WINDOWFRAMEUTILS_H

#include <QString>
#include <QtGlobal>
#include <functional>

class QWidget;
class QWindow;
class QQuickWindow;
class QImage;

class WindowFrameUtils {
public:
    enum class CornerPreference { Default = 0, DoNotRound = 1, Round = 2, RoundSmall = 3 };
    enum class CaptureBounds { Default, WindowsVisibleFrame };

    [[nodiscard]] static QString composeWindowTitle(const QString &name, const QString &detail) {
        if (detail.isEmpty())
            return name;
        if (name.isEmpty())
            return detail;
        // Match Qt's Windows and X11/Wayland separators. Cocoa displays the supplied title.
#ifdef Q_OS_WIN
        return name + QStringLiteral(" - ") + detail;
#else
        return name + QStringLiteral(" \u2014 ") + detail;
#endif
    }

    static void applyFrameEffects(QWidget *widget);
    static void applyFrameEffects(QWindow &window);
    static void applyPopupEffects(QWidget *widget,
                                  CornerPreference cornerPreference = CornerPreference::Round);
    static void applyPopupEffects(QWindow &window,
                                  CornerPreference cornerPreference = CornerPreference::Round);
    // macOS: extends the content view under the title bar and hides the title,
    // so a custom title bar can reclaim that row and the traffic lights can be
    // moved inside it. Idempotent, safe to call on every show.
    static void mergeTitleBarIntoContent(QWidget *widget);
    static void mergeTitleBarIntoContent(QWindow &window);
    // Screenshot harness only, called on the GUI thread. macOS 14.4+ first uses
    // own-process ScreenCaptureKit window capture (native corners and shadows).
    // AppKit frame caching is a fallback, not a system-compositor screenshot.
    // Windows/X11 can opt into isolated desktop pixel capture, including native
    // decorations actually supplied by the runner. Windows can also render the
    // nonclient frame with PrintWindow and combine it with an unscaled QWidget
    // client grab (windows-printwindow-frame-qt-client) when desktop capture is
    // unavailable. This mixed-source image does not guarantee DWM effects. The
    // final fallback is Qt client content. captureMethod reports the source.
    // WindowsVisibleFrame crops a Windows desktop capture to the DWM frame bounds.
    // No screen-recording permission is requested.
    [[nodiscard]] static bool captureWindowChrome(QWidget *widget, const QString &filePath,
                                                  QString *captureMethod = nullptr,
                                                  CaptureBounds bounds = CaptureBounds::Default);
    [[nodiscard]] static bool captureWindowChrome(QQuickWindow &window, const QString &filePath,
                                                 QString *captureMethod = nullptr,
                                                 CaptureBounds bounds = CaptureBounds::Default);
    // Screenshot harness only. Returns native client pixels at the window's device scale.
    [[nodiscard]] static QImage capturePresentedClient(QWidget *widget, QString &reason);
    [[nodiscard]] static QImage capturePresentedClient(QQuickWindow &window, QString &reason);

private:
    static bool captureChrome(QWindow *window, const std::function<QImage()> &client,
                              const QString &filePath, QString *captureMethod, CaptureBounds bounds);
};

#if !defined(Q_OS_WIN) && !defined(Q_OS_MAC)
inline void WindowFrameUtils::applyFrameEffects(QWidget *widget) {
    Q_UNUSED(widget);
}
inline void WindowFrameUtils::applyFrameEffects(QWindow &) {}
#endif

#if !defined(Q_OS_MAC)
inline void WindowFrameUtils::mergeTitleBarIntoContent(QWidget *widget) {
    Q_UNUSED(widget);
}
inline void WindowFrameUtils::mergeTitleBarIntoContent(QWindow &) {}
#endif

#if !defined(Q_OS_WIN)
inline void WindowFrameUtils::applyPopupEffects(QWidget *widget,
                                                CornerPreference cornerPreference) {
    Q_UNUSED(widget);
    Q_UNUSED(cornerPreference);
}

inline void WindowFrameUtils::applyPopupEffects(QWindow &, CornerPreference) {
}
#endif

#endif // WINDOWFRAMEUTILS_H
