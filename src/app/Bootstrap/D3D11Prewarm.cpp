#include "D3D11Prewarm.h"

#ifdef Q_OS_WIN
#  include <d3d11.h>
#  include <d3d11_1.h>
#  include <objbase.h>
#  include <private/vs_test_p.h>

#  include <atomic>
#  include <future>
#  include <mutex>

namespace {
    struct PrewarmState {
        ID3D11Device *device = nullptr;
        ID3D11DeviceContext *context = nullptr;
    };

    void releaseState(PrewarmState &state) {
        if (state.context) {
            state.context->Release();
            state.context = nullptr;
        }
        if (state.device) {
            state.device->Release();
            state.device = nullptr;
        }
    }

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
        if (FAILED(result) || !isRenderable(state.device, state.context))
            releaseState(state);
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
    releaseState(ready);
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
