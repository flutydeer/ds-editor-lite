#include "D3D11Prewarm.h"

#ifdef Q_OS_WIN
#  include <d3d11.h>
#  include <d3d11_1.h>
#  include <objbase.h>
#  include <private/vs_test_p.h>
#  include <wrl/client.h>
#  include <QQuickWindow>
#  include <QQuickGraphicsConfiguration>
#  include <QPointer>
#  include <QVariant>

#  include <array>
#  include <atomic>
#  include <chrono>
#  include <future>
#  include <mutex>
#  include <system_error>

namespace {
    struct PrewarmState {
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;

        QQuickGraphicsDevice graphicsDevice() const {
            return QQuickGraphicsDevice::fromDeviceAndContext(device.Get(), context.Get());
        }
    };

    // Qt's D3D11 backend rejects devices that cannot create Shader Model 5.0
    // shaders or offset constant buffers, then retries with WARP. Importing a
    // prewarmed device bypasses those checks, so apply the same smoke test here.
    bool isRenderable(ID3D11Device *device, ID3D11DeviceContext *context) {
        if (!device || !context)
            return false;
        ID3D11DeviceContext1 *context1 = nullptr;
        if (FAILED(context->QueryInterface(__uuidof(ID3D11DeviceContext1),
                                           reinterpret_cast<void **>(&context1))) ||
            !context1)
            return false;
        context1->Release();
        ID3D11VertexShader *testShader = nullptr;
        if (FAILED(device->CreateVertexShader(g_testVertexShader, sizeof(g_testVertexShader),
                                              nullptr, &testShader)) ||
            !testShader)
            return false;
        testShader->Release();
        D3D11_FEATURE_DATA_D3D11_OPTIONS options{};
        if (FAILED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options,
                                               sizeof(options))) ||
            !options.ConstantBufferOffsetting)
            return false;
        return true;
    }

    PrewarmState createDevice() {
        PrewarmState state;
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
        D3D_FEATURE_LEVEL obtained{};
        const HRESULT result = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
            ARRAYSIZE(levels), D3D11_SDK_VERSION, &state.device, &obtained, &state.context);
        if (FAILED(result) || !isRenderable(state.device.Get(), state.context.Get()))
            state = {};
        if (SUCCEEDED(comResult))
            CoUninitialize();
        return state;
    }

    std::once_flag startOnce;
    std::once_flag takeOnce;
    std::future<PrewarmState> future;
    // Allow a cascade or a menu switch while the first slot is being replenished.
    std::array<std::future<PrewarmState>, 2> popupDevices;
    constexpr auto popupDeviceKey = "_litePopupDevice";
    QList<QPointer<QQuickWindow>> hiddenPopups;
    PrewarmState ready;
    std::atomic<bool> claimed{false};

    void releaseHiddenPopup(QQuickWindow &window) {
        if (window.isVisible() || window.isExposed() || hiddenPopups.contains(&window))
            return;
        const bool persistentGraphics = window.isPersistentGraphics();
        const bool persistentScene = window.isPersistentSceneGraph();
        window.setPersistentGraphics(false);
        window.setPersistentSceneGraph(false);
        window.releaseResources();
        window.setPersistentSceneGraph(persistentScene);
        window.setPersistentGraphics(persistentGraphics);
        // These flags are hints. Never drop an imported pair while Qt still uses it.
        if (!window.rhi() && !window.isSceneGraphInitialized() &&
            window.property(popupDeviceKey).isValid()) {
            window.setGraphicsDevice({});
            window.setProperty(popupDeviceKey, {});
        }
    }
} // namespace

void D3D11Prewarm::start() {
    std::call_once(startOnce, [] { future = std::async(std::launch::async, createDevice); });
}

QQuickGraphicsDevice D3D11Prewarm::takeDevice() {
    if (!future.valid())
        return {};
    std::call_once(takeOnce, [] { ready = future.get(); });
    if (!ready.device || !ready.context)
        return {};
    if (claimed.exchange(true))
        return {};
    return ready.graphicsDevice();
}

void D3D11Prewarm::startForPopups() {
    if (QQuickWindow::graphicsApi() != QSGRendererInterface::Direct3D11)
        return;
    for (auto &slot : popupDevices) {
        if (slot.valid())
            continue;
        try {
            slot = std::async(std::launch::async, createDevice);
        } catch (const std::system_error &) {
            // Thread creation is optional. Qt can still create the device on demand.
            return;
        }
    }
}

void D3D11Prewarm::preparePopup(QQuickWindow &window) {
    hiddenPopups.removeAll(&window);
    // Never wait in a show event. Rapid openings can still use Qt's normal device path.
    if (window.isSceneGraphInitialized() || !window.graphicsDevice().isNull() ||
        window.rendererInterface()->graphicsApi() != QSGRendererInterface::Direct3D11)
        return;
    const auto configuration = window.graphicsConfiguration();
    if (configuration.prefersSoftwareDevice() || configuration.isDebugLayerEnabled())
        return;
    for (auto &slot : popupDevices) {
        if (!slot.valid() || slot.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            continue;
        auto state = slot.get();
        if (!state.device || FAILED(state.device->GetDeviceRemovedReason()))
            continue;
        // An immediate context belongs to one QRhi. Keep the imported pair alive
        // until the window has stopped its render thread, including across hides.
        window.setGraphicsDevice(state.graphicsDevice());
        window.setProperty(popupDeviceKey, QVariant::fromValue(std::move(state)));
        startForPopups();
        return;
    }
}

void D3D11Prewarm::popupHidden(QQuickWindow &window) {
    if (window.rendererInterface()->graphicsApi() != QSGRendererInterface::Direct3D11 ||
        (!window.graphicsDevice().isNull() && !window.property(popupDeviceKey).isValid()))
        return;
    // Keep recent cascades hot without retaining a device for every singer or control.
    constexpr int limit = 8;
    hiddenPopups.removeIf([&](const auto &item) { return !item || item == &window; });
    hiddenPopups.append(&window);
    if (hiddenPopups.size() <= limit)
        return;
    // Finish the current hide/switch before asking the render thread to stop.
    auto *old = hiddenPopups.takeFirst().data();
    QMetaObject::invokeMethod(old, [old] { releaseHiddenPopup(*old); }, Qt::QueuedConnection);
}

void D3D11Prewarm::release() {
    hiddenPopups.clear();
    popupDevices = {};
    if (future.valid())
        std::call_once(takeOnce, [] { ready = future.get(); });
    ready = {};
}
#else
void D3D11Prewarm::start() {
}

QQuickGraphicsDevice D3D11Prewarm::takeDevice() {
    return {};
}

void D3D11Prewarm::startForPopups() {
}

void D3D11Prewarm::preparePopup(QQuickWindow &) {
}

void D3D11Prewarm::popupHidden(QQuickWindow &) {
}

void D3D11Prewarm::release() {
}
#endif
