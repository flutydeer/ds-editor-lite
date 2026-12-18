#include "QuickGraphicsSharing.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQuickGraphicsDevice>
#include <QQuickWindow>
#include <QSGRendererInterface>

namespace {
    Q_LOGGING_CATEGORY(lcQuickGraphics, "dseditor.quick.graphics");

    bool usesGuiThreadRenderLoop(QSGRendererInterface::GraphicsApi api) {
        // OpenGL uses a separate render thread on platforms with ThreadedOpenGL.
        bool basic = api == QSGRendererInterface::OpenGL;
        if (qEnvironmentVariableIntValue("QML_BAD_GUI_RENDER_LOOP") != 0)
            basic = true;
        else if (qEnvironmentVariableIntValue("QML_FORCE_THREADED_RENDERER") != 0)
            basic = false;

        const auto loop = qgetenv("QSG_RENDER_LOOP").trimmed().toLower();
        if (loop == "basic" || loop == "windows")
            basic = true;
        else if (loop == "threaded")
            basic = false;
        return basic;
    }

    QQuickWindow *findDonor(const QQuickWindow &exclude) {
        if (auto *quick = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
            quick && quick != &exclude)
            return quick;
        for (auto *window : QGuiApplication::topLevelWindows()) {
            auto *quick = qobject_cast<QQuickWindow *>(window);
            if (quick && quick != &exclude)
                return quick;
        }
        return nullptr;
    }
}

void QuickGraphicsSharing::adopt(QQuickWindow &window, QQuickWindow *donor) {
    if (window.isSceneGraphInitialized() || !window.graphicsDevice().isNull())
        return;
    if (!donor || donor == &window)
        donor = findDonor(window);
    if (!donor || !donor->isSceneGraphInitialized() || !donor->rhi())
        return;

    auto *iface = donor->rendererInterface();
    if (!iface)
        return;
    const auto api = iface->graphicsApi();
    if (api == QSGRendererInterface::Software || api == QSGRendererInterface::Null ||
        api == QSGRendererInterface::Unknown)
        return;

    QQuickGraphicsDevice device;
    if (usesGuiThreadRenderLoop(api)) {
        // All windows render on the GUI thread, so they can share one QRhi.
        device = QQuickGraphicsDevice::fromRhi(donor->rhi());
        qCDebug(lcQuickGraphics) << "sharing QRhi from" << donor << "with" << &window;
    } else if (api == QSGRendererInterface::Direct3D12) {
        // A D3D12 device is free-threaded. Each QRhi creates its own command queue
        // and allocators while sharing the device.
        void *nativeDevice =
            iface->getResource(donor, QSGRendererInterface::DeviceResource);
        if (!nativeDevice)
            return;
        device = QQuickGraphicsDevice::fromDeviceAndContext(nativeDevice, nullptr);
        qCDebug(lcQuickGraphics) << "sharing D3D12 device from" << donor << "with" << &window;
    } else {
        // Other backends bind a QRhi to one render thread. Sharing it between
        // on-screen windows is unsafe unless the render loop is single threaded.
        return;
    }
    if (!device.isNull())
        window.setGraphicsDevice(device);
}
