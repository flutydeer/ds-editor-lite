#pragma once

#include <QQuickGraphicsDevice>

// Creates a D3D11 device on a worker thread so window construction can overlap
// the driver initialization. Call release() only after the window is destroyed.
namespace D3D11Prewarm {
    void start();
    QQuickGraphicsDevice takeDevice();
    void release();
} // namespace D3D11Prewarm
