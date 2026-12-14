#ifndef APPENVIRONMENT_H
#define APPENVIRONMENT_H

#include "AppHostMode.h"
#include "Global/AppOptionsGlobal.h"

#include <optional>

class QQuickWindow;

// Application-wide Qt environment setup split around QCoreApplication construction.
namespace AppEnvironment {

    // Must be called before the selected Qt application object is constructed. GUI-only platform
    // attributes are skipped for the QCore host.
    void preInit(AppHostMode hostMode);

    // Configure native windows before constructing a GUI application.
    void configureGuiPlatform();

    // Qt Quick selects one API for the process when the first Quick window is constructed.
    void configureGraphicsBackend(AppOptionsGlobal::GraphicsBackend preference,
                                  std::optional<AppOptionsGlobal::GraphicsBackend> commandLine);
    bool hasGraphicsBackendEnvironment();
    AppOptionsGlobal::GraphicsBackend graphicsBackend(const QQuickWindow &window);

#ifdef Q_OS_WIN
    void installWindowsGraphicsCleanup();
#endif

#ifdef Q_OS_MACOS
    // Cocoa forwards reopen requests to the delegate installed before QApplication starts.
    void installMacReopenDelegate();
#endif

    // Must be called after the selected Qt application object is constructed. Common metadata is
    // installed for both hosts; styles, fonts, and widget defaults are GUI-only.
    void postInit(AppHostMode hostMode);

} // namespace AppEnvironment

#endif // APPENVIRONMENT_H
