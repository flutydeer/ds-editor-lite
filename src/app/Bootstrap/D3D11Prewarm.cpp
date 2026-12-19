#include "D3D11Prewarm.h"

#ifdef Q_OS_WIN
#  include <d3d11.h>
#  include <objbase.h>

#  include <atomic>
#  include <future>
#  include <mutex>

namespace {
    struct PrewarmState {
        ID3D11Device *device = nullptr;
        ID3D11DeviceContext *context = nullptr;
    };

    PrewarmState createDevice() {
        PrewarmState state;
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                            D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        D3D_FEATURE_LEVEL obtained{};
        const HRESULT result = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
            ARRAYSIZE(levels), D3D11_SDK_VERSION, &state.device, &obtained, &state.context);
        if (FAILED(result)) {
            if (state.context) {
                state.context->Release();
                state.context = nullptr;
            }
            if (state.device) {
                state.device->Release();
                state.device = nullptr;
            }
        }
        if (SUCCEEDED(comResult))
            CoUninitialize();
        return state;
    }

    std::once_flag startOnce;
    std::once_flag takeOnce;
    std::future<PrewarmState> future;
    PrewarmState ready;
    std::atomic<bool> claimed{false};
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
    // The immediate context belongs to a single QRhi. Later document windows
    // create their own device through Qt's normal backend path.
    if (claimed.exchange(true))
        return {};
    return QQuickGraphicsDevice::fromDeviceAndContext(ready.device, ready.context);
}

void D3D11Prewarm::release() {
    if (!future.valid())
        return;
    std::call_once(takeOnce, [] { ready = future.get(); });
    if (ready.context) {
        ready.context->Release();
        ready.context = nullptr;
    }
    if (ready.device) {
        ready.device->Release();
        ready.device = nullptr;
    }
}
#else
void D3D11Prewarm::start() {
}

QQuickGraphicsDevice D3D11Prewarm::takeDevice() {
    return {};
}

void D3D11Prewarm::release() {
}
#endif
