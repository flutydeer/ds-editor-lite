#include "PresentedClientCapture.h"

#include <QScopeGuard>
#include <QSemaphore>
#include <QWidget>
#include <QWindow>

#include <windows.h>
#include <roapi.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <cstring>
#include <memory>

namespace {
    namespace Capture = winrt::Windows::Graphics::Capture;
    namespace GraphicsDx = winrt::Windows::Graphics::DirectX;
    using Capture::GraphicsCaptureItem;

    QRect nativeRect(const RECT &r) {
        return {r.left, r.top, r.right - r.left, r.bottom - r.top};
    }

    void closeCapture(const winrt::Windows::Foundation::IClosable &object) noexcept {
        try {
            object.Close();
        } catch (const winrt::hresult_error &) {
            // A lost capture session may already have closed its frame pool.
        }
    }

    QRect clientInFrame(HWND hwnd, const QSize &imageSize) {
        RECT client{}, frame{};
        POINT origin{};
        if (!GetClientRect(hwnd, &client) || !ClientToScreen(hwnd, &origin))
            return {};
        const QSize clientSize = nativeRect(client).size();
        if (clientSize == imageSize)
            return {QPoint(), clientSize};
        if (FAILED(
                DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))) ||
            nativeRect(frame).size() != imageSize) {
            if (!GetWindowRect(hwnd, &frame) || nativeRect(frame).size() != imageSize)
                return {};
        }
        const QRect area(QPoint(origin.x - frame.left, origin.y - frame.top), clientSize);
        return QRect(QPoint(), imageSize).contains(area) ? area : QRect();
    }
}

QImage capturePresentedClient(QWidget &window, QString &reason) {
    if (window.isWindow() && window.windowHandle())
        return capturePresentedClient(*window.windowHandle(), reason);
    reason = QStringLiteral("The test window is not available for capture");
    return {};
}

QImage capturePresentedClient(QWindow &window, QString &reason) {
    const auto hwnd = window.handle() ? reinterpret_cast<HWND>(window.winId()) : nullptr;
    DWORD pid = 0;
    if (!hwnd || !window.isTopLevel() || !window.isVisible() ||
        !GetWindowThreadProcessId(hwnd, &pid) || pid != GetCurrentProcessId()) {
        reason = QStringLiteral("The test window is not available for capture");
        return {};
    }
    const HRESULT apartment = RoInitialize(RO_INIT_SINGLETHREADED);
    const auto uninitialize = qScopeGuard([&] {
        if (SUCCEEDED(apartment))
            RoUninitialize();
    });
    try {
        if (apartment != RPC_E_CHANGED_MODE)
            winrt::check_hresult(apartment);
        if (!Capture::GraphicsCaptureSession::IsSupported()) {
            reason = QStringLiteral("Windows Graphics Capture is unavailable in this session");
            return {};
        }
        auto factory =
            winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        winrt::check_hresult(factory->CreateForWindow(hwnd, winrt::guid_of<GraphicsCaptureItem>(),
                                                      winrt::put_abi(item)));
        const auto size = item.Size();
        const QSize pixels(size.Width, size.Height);
        const auto client = clientInFrame(hwnd, pixels);
        if (client.isEmpty() || client.size() != window.size() * window.devicePixelRatio()) {
            reason = QStringLiteral("The compositor frame does not match the client geometry");
            return {};
        }
        winrt::com_ptr<ID3D11Device> device;
        winrt::com_ptr<ID3D11DeviceContext> context;
        const auto createDevice = [&](D3D_DRIVER_TYPE type) {
            context = nullptr;
            device = nullptr;
            return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr,
                                     context.put());
        };
        if (FAILED(createDevice(D3D_DRIVER_TYPE_HARDWARE)))
            winrt::check_hresult(createDevice(D3D_DRIVER_TYPE_WARP));
        GraphicsDx::Direct3D11::IDirect3DDevice captureDevice{nullptr};
        winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
            device.as<IDXGIDevice>().get(),
            reinterpret_cast<IInspectable **>(winrt::put_abi(captureDevice))));
        auto pool = Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(
            captureDevice, GraphicsDx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
        auto session = pool.CreateCaptureSession(item);
        const auto close = qScopeGuard([&] {
            closeCapture(session);
            closeCapture(pool);
        });
        if (auto cursor = session.try_as<Capture::IGraphicsCaptureSession2>())
            cursor.IsCursorCaptureEnabled(false);
        const auto arrived = std::make_shared<QSemaphore>();
        const auto token = pool.FrameArrived([arrived](auto &&, auto &&) { arrived->release(); });
        const auto revoke = qScopeGuard([&] { pool.FrameArrived(token); });
        session.StartCapture();
        if (!arrived->tryAcquire(1, 2000)) {
            reason = QStringLiteral("No compositor frame arrived within two seconds");
            return {};
        }
        const auto frame = pool.TryGetNextFrame();
        if (!frame || frame.ContentSize().Width != size.Width ||
            frame.ContentSize().Height != size.Height || clientInFrame(hwnd, pixels) != client) {
            reason = QStringLiteral("The test window changed during capture");
            return {};
        }
        using Access = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
        winrt::com_ptr<ID3D11Texture2D> source;
        winrt::check_hresult(
            frame.Surface().as<Access>()->GetInterface(IID_PPV_ARGS(source.put())));
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = UINT(client.width());
        desc.Height = UINT(client.height());
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        winrt::com_ptr<ID3D11Texture2D> staging;
        winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        const D3D11_BOX region{UINT(client.x()),         UINT(client.y()),          0,
                               UINT(client.right() + 1), UINT(client.bottom() + 1), 1};
        context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, source.get(), 0, &region);
        D3D11_MAPPED_SUBRESOURCE read{};
        winrt::check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &read));
        const auto unmap = qScopeGuard([&] { context->Unmap(staging.get(), 0); });
        QImage result(client.size(), QImage::Format_ARGB32_Premultiplied);
        if (result.isNull()) {
            reason = QStringLiteral("Cannot allocate the client image");
            return {};
        }
        for (int y = 0; y < result.height(); ++y)
            std::memcpy(result.scanLine(y),
                        static_cast<const uchar *>(read.pData) + y * qsizetype(read.RowPitch),
                        size_t(result.width()) * 4);
        return result;
    } catch (const winrt::hresult_error &error) {
        reason = QStringLiteral("Windows Graphics Capture returned 0x%1")
                     .arg(quint32(error.code()), 8, 16, QLatin1Char('0'));
        return {};
    }
}
