#include "EditorSystemGestureSuppressor.h"
#include "EditorInputSurface.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QWidget>
#include <QWindow>
#include <algorithm>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace {
    QList<EditorInputSurface> &claimedSurfaces() {
        static QList<EditorInputSurface> surfaces;
        return surfaces;
    }

#ifdef Q_OS_WIN
    // Windows asks the window under the contact whether it wants the
    // press-and-hold gesture, once per contact. The message lives in tpcshrd.h
    // next to a pile of MIDL-generated tablet interfaces, which is not worth
    // pulling into a Qt translation unit, so the two values are spelled out.
    // Both are stable since Windows 7: WM_TABLET_QUERYSYSTEMGESTURESTATUS is
    // WM_TABLET_DEFBASE (0x02C0) + 12.
    constexpr UINT wmTabletQuerySystemGestureStatus = 0x02CC;
    constexpr LRESULT tabletDisablePressAndHold = 0x00000001;

    // Is this native window one of the editor windows, or a native child of
    // one? GA_ROOT walks up to the top-level window, which is what the widgets
    // are registered as.
    bool coversWindow(const HWND window) {
        const HWND root = GetAncestor(window, GA_ROOT);
        if (!root)
            return false;
        for (const auto &surface : claimedSurfaces()) {
            const auto *handle = surface.renderWindow();
            if (handle && handle->handle() && reinterpret_cast<HWND>(handle->winId()) == root)
                return true;
        }
        return false;
    }

    // Answers the query, and does nothing else: the pen hover shim in
    // EditorPenHoverWatcher reads the same message stream, and Qt's own pointer
    // handling has to keep seeing every message it is not the answer to.
    class PressAndHoldFilter final : public QAbstractNativeEventFilter {
    public:
        bool nativeEventFilter(const QByteArray &eventType, void *message,
                               qintptr *result) override {
            if (!message || !eventType.startsWith("windows_"))
                return false;

            const auto *msg = static_cast<MSG *>(message);
            if (msg->message != wmTabletQuerySystemGestureStatus)
                return false;

            // The long press is owned by the touch gesture layer on every
            // registered editor window, so the platform never gets to keep it.
            if (!coversWindow(msg->hwnd))
                return false;

            *result = tabletDisablePressAndHold;
            return true;
        }
    };
#endif // Q_OS_WIN

} // namespace

namespace EditorSystemGestureSuppressor {

    void addWindow(const EditorInputSurface &surface) {
        if (!surface)
            return;

        auto &surfaces = claimedSurfaces();
        surfaces.removeIf([](const auto &entry) { return !entry; });
        if (std::none_of(surfaces.cbegin(), surfaces.cend(), [&](const auto &entry) {
                return entry.object() == surface.object();
            }))
            surfaces.append(surface);

        auto *app = QCoreApplication::instance();
        if (!app)
            return;
        static bool installed = false;
        if (installed)
            return;
        installed = true;
#ifdef Q_OS_WIN
        // Never removed: it has to outlive every widget, and it answers nothing
        // while the window is not one of ours.
        app->installNativeEventFilter(new PressAndHoldFilter);
#else
        // Other platforms have no equivalent system gesture here, so the
        // touch layer's own long press is never contested.
        Q_UNUSED(app)
#endif
    }

} // namespace EditorSystemGestureSuppressor
