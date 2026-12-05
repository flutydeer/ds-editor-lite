#include "EditorSystemGestureSuppressor.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QQuickItem>
#include <QWindow>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace {
#ifdef Q_OS_WIN
    QList<QPointer<QQuickItem>> &claimedSurfaces() {
        static QList<QPointer<QQuickItem>> surfaces;
        return surfaces;
    }

    // Windows asks the window under the contact whether it wants the
    // press-and-hold gesture, once per contact. The message lives in tpcshrd.h
    // next to a pile of MIDL-generated tablet interfaces, which is not worth
    // pulling into a Qt translation unit, so the two values are spelled out.
    // Both are stable since Windows 7: WM_TABLET_QUERYSYSTEMGESTURESTATUS is
    // WM_TABLET_DEFBASE (0x02C0) + 12.
    constexpr UINT wmTabletQuerySystemGestureStatus = 0x02CC;
    constexpr LRESULT tabletDisablePressAndHold = 0x00000001;

    // A native child receives the same gesture policy as its editor window.
    bool coversWindow(const HWND window) {
        const HWND root = GetAncestor(window, GA_ROOT);
        if (!root)
            return false;
        for (const auto &surface : claimedSurfaces()) {
            const auto *handle = quickRenderWindow(surface);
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

    void addWindow(QQuickItem *surface) {
#ifdef Q_OS_WIN
        if (!surface)
            return;

        auto &surfaces = claimedSurfaces();
        surfaces.removeAll(nullptr);
        if (!surfaces.contains(surface))
            surfaces.append(surface);

        auto *app = QCoreApplication::instance();
        if (!app)
            return;
        static bool installed = false;
        if (installed)
            return;
        installed = true;
        app->installNativeEventFilter(new PressAndHoldFilter);
#else
        Q_UNUSED(surface)
#endif
    }

} // namespace EditorSystemGestureSuppressor
