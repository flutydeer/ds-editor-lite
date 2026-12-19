#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Mcp/EditorMcpController.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/EditorApplication.h"
#include "Bootstrap/CrashHandler.h"
#include "Bootstrap/D3D11Prewarm.h"
#include "Bootstrap/ExternalOpenRequestQueue.h"
#include "Bootstrap/HeadlessOpenRequestQueue.h"
#include "Bootstrap/HeadlessTerminationHandler.h"
#include "Bootstrap/LoggingBootstrap.h"
#include "Bootstrap/Restarter.h"
#include "Bootstrap/ShutdownMonitor.h"
#include "Bootstrap/SecondaryHandoff.h"
#include "Bootstrap/SingleInstanceCoordinator.h"
#include "Bootstrap/SingleInstanceIdentity.h"
#include "Bootstrap/StartupArguments.h"
#include "Bootstrap/StartupDialog.h"
#include "Bootstrap/WindowPlacement.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GraphicsBackend.h"
#include <lite/PackageManager/PackageManager.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include "UI/Window/MainWindow.h"
#include "UI/Window/DocumentWindowManager.h"
#include "Utils/UiLanguageManager.h"
#include "Utils/WindowChromeCapture.h"
#include <lite/ProductMetadata.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>
#include <QUuid>

#include <atomic>
#include <cstdlib>
#include <memory>

int main(int argc, char *argv[]) {
    QElapsedTimer mstimer;
    mstimer.start();

    const auto hostMode = StartupArguments::preparseHostMode(argc, argv);
    if (hostMode == AppHostMode::Gui)
        D3D11Prewarm::start();
    AppEnvironment::preInit(hostMode);
    std::unique_ptr<QCoreApplication> application;
    if (hostMode == AppHostMode::Gui)
        application = std::make_unique<EditorApplication>(argc, argv);
    else
        application = std::make_unique<HeadlessApplication>(argc, argv);
    AppEnvironment::postInit(hostMode);
    const auto parsedArguments = StartupArguments::parseApplicationArguments();
    if (!parsedArguments.isValid()) {
        QTextStream(stderr) << "Invalid startup argument " << parsedArguments.error->option << ": "
                            << parsedArguments.error->message << Qt::endl;
        return EXIT_FAILURE;
    }
    if (parsedArguments.hostMode != hostMode) {
        QTextStream(stderr) << "Startup host mode changed during full argument parsing" << Qt::endl;
        return EXIT_FAILURE;
    }
    const auto &startupPaths = parsedArguments.projectFilePaths;
    const auto nonInteractiveBootstrapErrors =
        hostMode == AppHostMode::Headless || !parsedArguments.automation.isEmpty() ||
        parsedArguments.graphicsBackend.has_value() ||
        (hostMode == AppHostMode::Gui &&
         QApplication::platformName().compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) ==
             0) ||
        qEnvironmentVariable("QT_QPA_PLATFORM")
                .compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0;
    const auto reportBootstrapError = [&](const QString &error) {
        if (!nonInteractiveBootstrapErrors) {
            StartupDialog dialog(StartupDialog::Kind::Critical,
                                 QString::fromLatin1(LiteProductMetadata::ProductName), error);
            if (dialog.status() == QQuickView::Ready) {
                dialog.exec();
                return;
            }
        }
        QTextStream(stderr) << LiteProductMetadata::ProductName << " bootstrap error: " << error
                            << Qt::endl;
    };
    SingleInstanceRequest startupRequest{
        QUuid::createUuid().toString(QUuid::WithoutBraces),
        startupPaths.isEmpty() ? SingleInstanceCommand::Activate
                               : SingleInstanceCommand::OpenProjects,
        startupPaths,
    };

    int result = EXIT_FAILURE;
    SingleInstanceCoordinator coordinator(hostMode);
    const auto runSecondaryHandoff = [&](const bool allowRecovery) {
        SecondaryHandoffOptions options;
        options.interactive = hostMode == AppHostMode::Gui && !nonInteractiveBootstrapErrors;
        options.allowTerminateRecovery = allowRecovery && options.interactive;
        SecondaryHandoffController controller(
            coordinator.serverName(),
            SingleInstanceIdentity::normalizeDataDirectory({}), hostMode);
        return controller.run(startupRequest, options);
    };
    const auto startResult = coordinator.start();
    if (startResult != SingleInstanceCoordinator::StartResult::Primary &&
        !nonInteractiveBootstrapErrors)
        AppEnvironment::configureGraphicsBackend(AppOptions::savedGraphicsBackend(), std::nullopt);
    switch (startResult) {
        case SingleInstanceCoordinator::StartResult::Secondary: {
            if (parsedArguments.graphicsBackend) {
                reportBootstrapError(QStringLiteral(
                    "Close the running editor before using --graphics-backend."));
                return EXIT_FAILURE;
            }
            if (!parsedArguments.automation.isEmpty()) {
                reportBootstrapError(QStringLiteral(
                    "Automation command-line options cannot be applied while another editor "
                    "instance is running"));
                return EXIT_FAILURE;
            }
            auto handoff = runSecondaryHandoff(true);
            if (handoff.restartAfterRecovery) {
                // Wait for the old process to leave (done in the recovery step),
                // then re-enter the normal lock race. If another instance won,
                // hand off to it instead of forcing ownership.
                coordinator.shutdown();
                if (coordinator.start() == SingleInstanceCoordinator::StartResult::Primary)
                    break;
                handoff = runSecondaryHandoff(false);
            }
            if (handoff.success()) {
                if (hostMode == AppHostMode::Headless) {
                    QTextStream(stderr)
                        << LiteProductMetadata::ProductName
                        << ": another editor instance is already running; the request was "
                           "taken over and no new Headless instance was started."
                        << Qt::endl;
                } else if (handoff.hostMode.contains(QStringLiteral("headless"),
                                                     Qt::CaseInsensitive)) {
                    // A fast handoff finishes before the progress dialog ever
                    // appears. An Explorer double-click still needs visible
                    // feedback, otherwise the launch simply vanishes.
                    const auto notice = QObject::tr(
                        "The request was taken over by a background instance. No window will "
                        "be opened.");
                    QTextStream(stderr) << LiteProductMetadata::ProductName << ": " << notice
                                        << Qt::endl;
                    if (!nonInteractiveBootstrapErrors) {
                        StartupDialog dialog(StartupDialog::Kind::Information,
                                             QString::fromLatin1(LiteProductMetadata::ProductName),
                                             notice);
                        dialog.exec();
                    }
                }
                return EXIT_SUCCESS;
            }
            const auto message = handoff.error.isEmpty()
                                     ? QStringLiteral(
                                           "Could not hand the request to the running instance.")
                                     : handoff.error;
            reportBootstrapError(message + QStringLiteral("\n\n") + handoff.diagnostics);
            return EXIT_FAILURE;
        }
        case SingleInstanceCoordinator::StartResult::Error:
            reportBootstrapError(coordinator.errorString());
            return EXIT_FAILURE;
        case SingleInstanceCoordinator::StartResult::Primary:
            break;
    }

    // Startup phase observability. The log line carries the primary instance
    // UUID and the startup request ID so a stalled phase can be correlated with
    // a secondary's handoff diagnostics. None of these reads take an inference
    // lock, so diagnostics stay available while the GPU is initializing.
    const auto logStage = [&](const QString &stage) {
        qInfo().noquote()
            << QStringLiteral("[startup] instance=%1 request=%2 stage=%3 elapsed_ms=%4")
                   .arg(coordinator.instanceId())
                   .arg(startupRequest.requestId)
                   .arg(stage)
                   .arg(QString::number(mstimer.elapsed()));
    };
    logStage(QStringLiteral("single_instance_resolved"));

    LoggingBootstrap::init();
    coordinator.setPrimaryStage(PrimaryStartupStage::Initializing);
    logStage(QStringLiteral("core_initializing"));

    // The watchdog thread exists from here on, inside the healthiest part of the
    // process, and it is never stopped again: the exit budget has to cover the late
    // Qt and static teardown, which is exactly what a stop-before-return would remove.
    auto &shutdownMonitor = ShutdownMonitor::instance();
    shutdownMonitor.start();

    // The earliest aboutToQuit fallback. Connecting it here puts it ahead of every
    // callback a subsystem registers later (inference disposal, automation stop), so
    // a blocking callback can no longer delay the commit that bounds the exit.
    AppContext *activeContext = nullptr;
    QObject::connect(application.get(), &QCoreApplication::aboutToQuit, application.get(),
                     [&activeContext] {
                         if (activeContext)
                             activeContext->commitShutdown();
                     });

    {
        // AppOptions must be constructed (and the UI language applied) before AppContext.
        auto options = std::make_unique<AppOptions>();
        if (hostMode == AppHostMode::Gui &&
            startResult == SingleInstanceCoordinator::StartResult::Primary)
            AppEnvironment::configureGraphicsBackend(options->appearance()->graphicsBackend,
                                                      parsedArguments.graphicsBackend);
        // The CI screenshot harness forces the frame mode for its own run only.
        // It never persists, so a capture run cannot change a user's settings.
        if (!qEnvironmentVariable("LITE_CHROME_CAPTURE").trimmed().isEmpty()) {
            const auto forcedFrame = qEnvironmentVariable("LITE_FORCE_NATIVE_FRAME").trimmed();
            if (!forcedFrame.isEmpty())
                options->appearance()->nativeFrameOverride = forcedFrame == QStringLiteral("1");
        }
        UiLanguageManager uiLanguageManager;
        uiLanguageManager.setPreference(options->general()->uiLanguage);

        // Construct the common composition first. GUI-only singletons are created only in Gui.
        AppContext appContext(std::move(options), hostMode);
        activeContext = &appContext;
        coordinator.noteMainThreadHeartbeat();
        logStage(QStringLiteral("core_ready"));

        if (hostMode == AppHostMode::Gui) {
            auto initialThemeId = qEnvironmentVariable("DS_EDITOR_THEME").trimmed();
            if (initialThemeId.isEmpty())
                initialThemeId = appOptions->appearance()->themeId;
            if (!ThemeManager::instance()->initialize(initialThemeId)) {
                const auto error = ThemeLoader::lastError();
                const auto fallbackThemeId = ThemeIds::defaultThemeId();
                qWarning("Failed to load initial theme '%s': %s", qPrintable(initialThemeId),
                         qPrintable(error));
                if (initialThemeId == fallbackThemeId ||
                    !ThemeManager::instance()->initialize(fallbackThemeId)) {
                    qFatal("Failed to load fallback theme '%s': %s", qPrintable(fallbackThemeId),
                           qPrintable(ThemeLoader::lastError()));
                }
            }
        }

        packageManager->initialize(appOptions->general()->packageSearchPaths);
        coordinator.noteMainThreadHeartbeat();
        logStage(QStringLiteral("packages_ready"));

        if (hostMode == AppHostMode::Headless) {
            QString error;
            if (!appContext.initializeDefaultDocument(&error)) {
                reportBootstrapError(
                    QStringLiteral("Failed to initialize the headless document: %1").arg(error));
                coordinator.stopAcceptingRequests();
                coordinator.shutdown();
                return EXIT_FAILURE;
            }
        }

        std::unique_ptr<HeadlessTerminationHandler> headlessTerminationHandler;
        bool headlessTerminationAccepted = false;
        if (hostMode == AppHostMode::Headless) {
            headlessTerminationHandler = std::make_unique<HeadlessTerminationHandler>();
            QString error;
            if (!headlessTerminationHandler->start(
                    [&](const HeadlessTerminationSignal signal) {
                        const auto signalName = headlessTerminationSignalName(signal);
                        const auto termination =
                            appContext.m_coreRuntime->application().requestTermination(
                                {
                                    .source = Automation::InvocationSource::InternalAutomation,
                                    .clientId = QStringLiteral("console-signal"),
                                },
                                Automation::ApplicationTerminationMode::Exit, true);
                        if (!termination) {
                            const auto &terminationError = termination.getError();
                            qWarning().noquote()
                                << QStringLiteral("Graceful headless exit after %1 was rejected: "
                                                  "%2 (%3)")
                                       .arg(signalName, terminationError.message,
                                            Automation::errorCodeName(terminationError.code));
                            return false;
                        }
                        // Only after the host committed the exit. Logging first would let
                        // a blocked log writer swallow a termination signal that the
                        // operator expects to end the process.
                        qInfo().noquote()
                            << QStringLiteral("Received %1; requesting graceful headless exit")
                                   .arg(signalName);
                        headlessTerminationAccepted = true;
                        return true;
                    },
                    error)) {
                reportBootstrapError(
                    QStringLiteral("Failed to install headless termination handling: %1")
                        .arg(error));
                coordinator.stopAcceptingRequests();
                coordinator.shutdown();
                return EXIT_FAILURE;
            }
        }

        auto hostServices = Automation::createPublicAutomationHostServices(
            *appContext.m_coreRuntime, appContext.m_appModel, appContext.m_synthrtEngine);

        if (hostMode == AppHostMode::Gui) {
            DocumentWindowManager windows(appContext);
            if (windows.keepsRunningWithoutWindows())
                QApplication::setQuitOnLastWindowClosed(false);
            auto &first = windows.createDocument();
            auto &w = *first.window;
            QObject::connect(&w, &QQuickWindow::sceneGraphInitialized, &w, [&w] {
                qInfo().noquote() << "[startup] graphics backend:"
                                  << GraphicsBackends::id(AppEnvironment::graphicsBackend(w));
            });
            windows.configureAutomation(hostServices);
            if (!startupPaths.isEmpty()) {
                // Opening files can query the output format before the first frame.
                appContext.initializeAudioSystem();
                windows.open(startupPaths, &first);
            }
            logStage(QStringLiteral("window_constructed"));
            ExternalOpenRequestQueue requestQueue(windows);
            coordinator.setAdmissionHandler(
                [&requestQueue](const SingleInstanceRequest &request) {
                    return requestQueue.take(request);
                });
            // Building the automation registry and HTTP server is not needed to
            // paint the first frame. Create the controller after the first swap
            // (or from the fallback timer), then open single-instance admission
            // only after that so a secondary request never sees a partial host.
            std::unique_ptr<Automation::EditorMcpController> mcpController;
            const auto initializeMcpController = [&appContext, &coordinator, &hostServices,
                                                  &mcpController, &logStage, hostMode,
                                                  automationOverrides =
                                                      parsedArguments.automation] {
                if (mcpController)
                    return;
                mcpController = std::make_unique<Automation::EditorMcpController>(
                    *appContext.m_coreRuntime, *appContext.m_appOptions, coordinator, hostMode,
                    automationOverrides, hostServices);
                coordinator.enableAdmission();
                logStage(QStringLiteral("event_loop_ready"));
            };
            QObject::connect(
                &w, &QQuickWindow::frameSwapped, &w,
                [initializeMcpController] { initializeMcpController(); }, Qt::QueuedConnection);
            QTimer::singleShot(300, &w, initializeMcpController);
            const auto audioInitialized = std::make_shared<std::atomic_bool>(false);
            QObject::connect(
                &w, &QQuickWindow::frameSwapped, &w,
                [&appContext, audioInitialized] {
                    bool expected = false;
                    if (audioInitialized->compare_exchange_strong(expected, true))
                        appContext.initializeAudioSystem();
                },
                Qt::QueuedConnection);
            w.setVisible(true);
            // Warm the popup windows and their first frames only after the main scene
            // is exposed, so the first real open shows already rendered content.
            QObject::connect(
                &w, &QQuickWindow::frameSwapped, &w,
                [&w] {
                    QTimer::singleShot(0, &w, [&w] { w.warmUpQuickPopups(); });
                },
                Qt::SingleShotConnection);
            QTimer::singleShot(300, &w, [&appContext] { appContext.initializeAudioSystem(); });
            coordinator.setPrimaryStage(PrimaryStartupStage::WindowShown);
            coordinator.noteMainThreadHeartbeat();
            logStage(QStringLiteral("window_shown"));
            windows.offerRecoveredDocuments();
            WindowChromeCapture::armIfRequested(w, windows);

            const auto time = static_cast<double>(mstimer.nsecsElapsed()) / 1000000.0;
            qInfo() << "App launched in" << time << "ms";

            CrashHandler crashHandler;
            result = application->exec();
            qInfo() << "Event loop finished";
            coordinator.stopAcceptingRequests();
        } else {
            DocumentWindowManager documents(appContext);
            documents.createDocument();
            documents.configureAutomation(hostServices);
            HeadlessOpenRequestQueue requestQueue(*appContext.m_coreRuntime, hostServices);
            const auto startupAdmission = requestQueue.take(startupRequest, true);
            if (!startupAdmission.taken)
                qWarning().noquote()
                    << QStringLiteral("Local startup request was not admitted: %1. Command-line "
                                      "project paths may not be opened.")
                           .arg(startupAdmission.error);
            coordinator.setAdmissionHandler(
                [&requestQueue](const SingleInstanceRequest &request) {
                    return requestQueue.take(request);
                });
            // A healthy Headless primary has no window. Admission depends on the
            // queue being usable, not on GUI or MCP readiness.
            coordinator.setPrimaryStage(PrimaryStartupStage::Ready);
            coordinator.enableAdmission();
            coordinator.noteMainThreadHeartbeat();
            logStage(QStringLiteral("headless_admission_open"));
            requestQueue.waitUntilIdle();
            coordinator.pauseRequestDispatchAndFlush();
            requestQueue.waitUntilIdle();
            if (headlessTerminationAccepted) {
                headlessTerminationHandler->stop();
                coordinator.stopAcceptingRequests();
                result = EXIT_SUCCESS;
            } else {
                Automation::EditorMcpController mcpController(
                    *appContext.m_coreRuntime, *appContext.m_appOptions, coordinator, hostMode,
                    parsedArguments.automation, hostServices);
                if (mcpController.nativeEndpoint().isEmpty()) {
                    const auto error =
                        mcpController.errorString().isEmpty()
                            ? QStringLiteral("Native automation endpoint failed to start")
                            : mcpController.errorString();
                    reportBootstrapError(error);
                    headlessTerminationHandler->stop();
                    coordinator.stopAcceptingRequests();
                    mcpController.shutdown();
                    coordinator.shutdown();
                    return EXIT_FAILURE;
                }
                coordinator.resumeRequestDispatch();
                const auto time = static_cast<double>(mstimer.nsecsElapsed()) / 1000000.0;
                qInfo() << "Headless host launched in" << time << "ms";
                CrashHandler crashHandler;
                result = application->exec();
                headlessTerminationHandler->stop();
                coordinator.stopAcceptingRequests();
            }
        }
        activeContext = nullptr;
    }
    coordinator.shutdown();
    D3D11Prewarm::release();
    // The watchdog is not stopped here: Restarter, the outer application object and
    // static teardown all run after this point, and C++ static teardown is one of the
    // phases that can hang. The process-lifetime thread ends with the process.
    return Restarter(QDir::currentPath()).restartOrExit(result);
}
