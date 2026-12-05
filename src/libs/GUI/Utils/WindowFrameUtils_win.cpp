#include <lite/GUI/Utils/WindowFrameUtils.h>

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/UxThemeDarkMode.h>

#ifdef Q_OS_WIN
#  include <QWidget>
#  include <QGuiApplication>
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

// ReSharper disable once CppParameterMayBeConstPtrOrRef
void WindowFrameUtils::applyFrameEffects(QWidget *widget) {
    if (!widget || !widget->winId())
        return;

    HWND hwnd = reinterpret_cast<HWND>(widget->winId());

    bool micaOn = false;
    const auto version = QSysInfo::productVersion();
    if (micaOn && version == "11") {
        // Enable Mica background
        auto backDropType = DWMSBT_MAINWINDOW;
        DwmSetWindowAttribute(hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backDropType, sizeof(backDropType));
        // Extend title bar blur effect into client area
        constexpr int mgn = -1;
        MARGINS margins = {mgn, mgn, mgn, mgn};
        DwmExtendFrameIntoClientArea(hwnd, &margins);
    }

    // Keep the default DWM border on the main window in both schemes — top-level rounded
    // windows conventionally have one. Borderless is popup-only for now.
    applyTheme(hwnd, kDwmColorDefault);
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
    // Match the menu (CMenu) border behaviour: in dark mode DWM draws a 1px light border so
    // the popup outline stays visible against the dark backdrop; in light mode it is suppressed
    // and the QSS border stands alone. Do not suppress the DWM border unconditionally.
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

void WindowFrameUtils::applyPopupEffects(QWidget *widget, const CornerPreference preference) {
    if (widget && widget->winId())
        ::applyPopupEffects(reinterpret_cast<HWND>(widget->winId()), preference);
}

void WindowFrameUtils::applyPopupEffects(QWindow &window, const CornerPreference preference) {
    if (QGuiApplication::platformName() == QStringLiteral("windows") && window.handle())
        ::applyPopupEffects(reinterpret_cast<HWND>(window.winId()), preference);
}

#endif
