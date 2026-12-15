#include "AppEnvironment.h"
#include "StartupArguments.h"

#include "Model/AppOptions/Options/GraphicsBackend.h"
#include "Utils/ApplicationLocale.h"
#include "Utils/FontManager.h"
#include <lite/ProductMetadata.h>
#include <lite/Support/Log.h>
#include <lite/Support/SystemUtils.h>

#include <QGuiApplication>
#include <QCoreApplication>
#include <QQuickWindow>
#include <QResource>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>

static void initializeResources() {
    Q_INIT_RESOURCE(lite_res);
}

namespace AppEnvironment {

    using AppOptionsGlobal::GraphicsBackend;

    static QSGRendererInterface::GraphicsApi graphicsApi(GraphicsBackend backend) {
        switch (backend) {
            case GraphicsBackend::Direct3D11: return QSGRendererInterface::Direct3D11;
            case GraphicsBackend::Direct3D12: return QSGRendererInterface::Direct3D12;
            case GraphicsBackend::Metal: return QSGRendererInterface::Metal;
            case GraphicsBackend::OpenGL: return QSGRendererInterface::OpenGL;
            case GraphicsBackend::Vulkan: return QSGRendererInterface::Vulkan;
            case GraphicsBackend::Software: return QSGRendererInterface::Software;
            case GraphicsBackend::Automatic: return QSGRendererInterface::Unknown;
        }
        Q_UNREACHABLE();
    }

    GraphicsBackend graphicsBackend(const QQuickWindow &window) {
        const auto api = window.rendererInterface()->graphicsApi();
        for (const auto &choice : GraphicsBackends::choices)
            if (graphicsApi(choice.backend) == api)
                return choice.backend;
        return GraphicsBackend::Automatic;
    }

    GraphicsBackendOverrides
        GraphicsBackendOverrides::fromEnvironment(std::optional<GraphicsBackend> commandLine,
                                                  const QProcessEnvironment &environment) {
        auto sceneGraph = environment.value(QStringLiteral("QMLSCENE_DEVICE"));
        if (sceneGraph.isEmpty())
            sceneGraph = environment.value(QStringLiteral("QT_QUICK_BACKEND"));
        return {commandLine, sceneGraph,
                !environment.value(QStringLiteral("QSG_RHI_BACKEND")).isEmpty()};
    }

    GraphicsBackendOverrides GraphicsBackendOverrides::current() {
        const auto arguments = StartupArguments::parseApplicationArguments();
        return fromEnvironment(arguments.isValid() ? arguments.graphicsBackend : std::nullopt);
    }

    void configureGraphicsBackend(GraphicsBackend preference,
                                  std::optional<GraphicsBackend> commandLine) {
        const auto overrides = GraphicsBackendOverrides::fromEnvironment(commandLine);
        auto backend = overrides.effective(preference, GraphicsBackend::Automatic);
        if (backend != GraphicsBackend::Automatic) {
            if (backend != GraphicsBackend::Software) {
                // Forcing the default adaptation bypasses Qt's platform capability check.
                if (!QGuiApplicationPrivate::platformIntegration()->hasCapability(
                        QPlatformIntegration::RhiBasedRendering))
                    backend = GraphicsBackend::Software;
                else if (!overrides.sceneGraph.isEmpty())
                    QQuickWindow::setSceneGraphBackend(QStringLiteral("rhi"));
            }
            QQuickWindow::setGraphicsApi(graphicsApi(backend));
        }
#ifdef Q_OS_WIN
        // Software windows rely on a timer for update requests. Its idle delay can
        // consume a full frame when Windows coarsens the process timer resolution.
        if (!qEnvironmentVariableIsSet("QT_QPA_UPDATE_IDLE_TIME") &&
            (backend == GraphicsBackend::Software ||
             (backend == GraphicsBackend::Automatic && overrides.sceneGraph == "software")))
            qputenv("QT_QPA_UPDATE_IDLE_TIME", "0");
#endif
    }

    void preInit(const AppHostMode hostMode) {
        initializeResources();
        ApplicationLocale::initialize();

        // output log to file
        qInstallMessageHandler(Log::handler);
        qputenv("QT_ASSUME_STDERR_HAS_CONSOLE", "1");
        if (hostMode == AppHostMode::Gui)
            configureGuiPlatform();
    }

    void configureGuiPlatform() {
#ifdef Q_OS_MACOS
        installMacReopenDelegate();
#endif
        qputenv("QT_ENABLE_HIGHDPI_SCALING", "1");
        QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
            Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    }

    void postInit(const AppHostMode hostMode) {
        QCoreApplication::setOrganizationName(QString::fromLatin1(LiteProductMetadata::Publisher));
        QCoreApplication::setApplicationName(QString::fromLatin1(LiteProductMetadata::ProductName));
        QCoreApplication::setApplicationVersion(QString::fromLatin1(LiteProductMetadata::Version));
        if (hostMode != AppHostMode::Gui)
            return;
#ifdef Q_OS_WIN
        installWindowsGraphicsCleanup();
#endif

        QGuiApplication::setApplicationDisplayName(
            QString::fromLatin1(LiteProductMetadata::ProductName));
        auto f = QFont();
        f.setHintingPreference(QFont::PreferNoHinting);
        f.setPixelSize(13);
        QGuiApplication::setFont(f);

        // Initialize FontManager to load custom fonts early (stays Meyers static)
        FontManager::instance();
    }

} // namespace AppEnvironment
