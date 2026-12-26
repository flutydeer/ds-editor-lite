#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/UxThemeDarkMode.h>

#ifdef Q_OS_WIN
#  include <QGuiApplication>
#  include <QQuickWindow>
#  include <QTimer>
#  include <QWindow>
#  include <dwmapi.h>

namespace {

    constexpr auto kImmersiveDarkMode = static_cast<DWMWINDOWATTRIBUTE>(20);
    constexpr auto kWindowCornerPreference = static_cast<DWMWINDOWATTRIBUTE>(33);
    constexpr auto kBorderColor = static_cast<DWMWINDOWATTRIBUTE>(34);
    // DWMWA_COLOR_DEFAULT: let DWM pick the border color for the current scheme
    constexpr COLORREF kDwmColorDefault = 0xFFFFFFFF;
    // DWMWA_COLOR_NONE: suppress the DWM window border entirely
    constexpr COLORREF kDwmColorNone = 0xFFFFFFFE;

    void applyTheme(HWND hwnd, const COLORREF borderColor) {
        const BOOL dark =
            ThemeManager::instance()->colorType() != ThemeManager::ThemeColorType::Light;
        // uxtheme's preferred app mode drives the system-drawn menus (title-bar
        // right-click, Alt+Space); DWMWA_USE_IMMERSIVE_DARK_MODE does not touch
        // them, so push both paths in sync.
        UxThemeDarkMode::updateFromColorType(dark != FALSE);
        DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &dark, sizeof(dark));

        // Update the border color for the new scheme. Do NOT force a synchronous non-client
        // refresh here (SetWindowPos with SWP_FRAMECHANGED + RedrawWindow with RDW_UPDATENOW):
        // issuing those from theme/show paths floods dwm.exe with synchronous cross-process
        // calls and can freeze the whole desktop compositor.
        DwmSetWindowAttribute(hwnd, kBorderColor, &borderColor, sizeof(borderColor));
    }

}

static void applyPopupEffects(HWND hwnd,
                              const WindowFrameUtils::CornerPreference cornerPreference) {
    DWMNCRENDERINGPOLICY renderingPolicy = DWMNCRP_ENABLED;
    DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &renderingPolicy,
                          sizeof(renderingPolicy));

    // NOTE: Do NOT call DwmExtendFrameIntoClientArea on these popups. Extending the DWM frame
    // into a frameless popup surface triggered a composition storm that froze dwm.exe
    // system-wide (confirmed by bisection, 2026-07), and it is not needed for the current
    // opaque popups anyway.

    const INT corner = static_cast<INT>(cornerPreference);
    DwmSetWindowAttribute(hwnd, kWindowCornerPreference, &corner, sizeof(corner));
    // Keep the DWM border in dark mode so the popup stays visible against the backdrop.
    const bool dark = ThemeManager::instance()->colorType() != ThemeManager::ThemeColorType::Light;
    // Popup windows can be shown before any frame window registers with
    // ThemeManager, so mirror the app-mode push here as well. The uxtheme side
    // is idempotent per color type, so double pushes are cheap.
    UxThemeDarkMode::updateFromColorType(dark);
    applyTheme(hwnd, dark ? kDwmColorDefault : kDwmColorNone);
}

void WindowFrameUtils::applyFrameEffects(QWindow &window) {
    if (QGuiApplication::platformName() == QStringLiteral("windows") && window.handle())
        applyTheme(reinterpret_cast<HWND>(window.winId()), kDwmColorDefault);
}

void WindowFrameUtils::applyPopupEffects(QWindow &window, const CornerPreference preference) {
    if (QGuiApplication::platformName() == QStringLiteral("windows") && window.handle())
        ::applyPopupEffects(reinterpret_cast<HWND>(window.winId()), preference);
}

void WindowFrameUtils::deferPopupReveal(QQuickWindow &window) {
    if (QGuiApplication::platformName() != QStringLiteral("windows") || !window.handle())
        return;
    // The native show precedes Quick's first present. DWM can compose the new
    // frame while the previous contents of a reused surface remain hidden.
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    const BOOL cloak = TRUE;
    if (FAILED(DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak))))
        return;

    auto *pending = new QTimer(&window);
    pending->setSingleShot(true);
    const auto reveal = [pending, &window, hwnd] {
        pending->stop();
        pending->deleteLater();
        if (!window.handle() || reinterpret_cast<HWND>(window.winId()) != hwnd)
            return;
        const BOOL cloak = FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &cloak, sizeof(cloak));
    };
    QObject::connect(&window, &QQuickWindow::frameSwapped, pending, [pending, reveal] {
        if (pending->isActive())
            reveal();
    }, Qt::QueuedConnection);
    QObject::connect(&window, &QWindow::visibleChanged, pending, [pending](bool visible) {
        // An already queued frame must not reveal a later opening.
        if (!visible) {
            pending->stop();
            pending->deleteLater();
        }
    });
    QObject::connect(pending, &QTimer::timeout, pending, reveal);
    pending->start(1000); // Fail open if the graphics backend stops presenting.
}

#endif
