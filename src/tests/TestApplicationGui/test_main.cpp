#include "tst_application_gui.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Bootstrap/AppDataPaths.h"
#include "Bootstrap/AppEnvironment.h"
#include "Utils/ApplicationLocale.h"
#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/RuntimeResourcesFixture.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/ClipboardSnapshot.h"

#include <lite/GUI/Theme/ThemeIds.h>
#include <lite/GUI/Theme/ThemeLoader.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <TalcsDevice/AudioDevice.h>

#include <QtTest/QTest>
#include <QApplication>
#include <QDir>
#include <QWindow>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>

#ifdef Q_OS_WIN
#  include <objbase.h>
#endif

ApplicationGuiTests::ApplicationGuiTests() = default;
ApplicationGuiTests::~ApplicationGuiTests() = default;

void ApplicationGuiTests::initTestCase() {
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        // Match the Windows plugin's COM lifetime across audio driver changes.
        const auto result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        QVERIFY2(SUCCEEDED(result) || result == RPC_E_CHANGED_MODE,
                 "Failed to initialize the offscreen GUI's COM apartment");
        comInitialized = SUCCEEDED(result);
    }
#endif
    QVERIFY(dataRoot.isValid());
    previousDataRoot = qgetenv("DSEL_TEST_DATA_ROOT");
    qputenv("DSEL_TEST_DATA_ROOT", dataRoot.path().toUtf8());
    dataRootInstalled = true;
    QVERIFY(TestSupport::initializeApplicationResources());
    QCOMPARE(AppDataPaths::testRoot(), QDir::cleanPath(dataRoot.path()));
    QApplication::setQuitOnLastWindowClosed(false);
    AppEnvironment::postInit(AppHostMode::Gui);

    auto options = std::make_unique<AppOptions>();
    QVERIFY(QDir::cleanPath(options->configPath()).startsWith(dataRoot.path() + '/'));
    const auto voicebankRoot = TestSupport::voicebankRoot();
    QVERIFY2(QDir::isAbsolutePath(voicebankRoot) && QFileInfo(voicebankRoot).isDir(),
             qPrintable(QStringLiteral("Voicebank fixture is unavailable: %1").arg(voicebankRoot)));
    options->general()->packageSearchPaths = {voicebankRoot};
    options->general()->defaultSingingLanguage = QStringLiteral("eng");
    options->inference()->autoStartInfer = false;
    options->inference()->executionProvider = QStringLiteral("CPU");
    options->inference()->cacheDirectory = dataRoot.filePath(QStringLiteral("cache"));
    options->appearance()->animationEnabled = false;
    // Only the opt-in capture process changes the fixture's theme. Ordinary tests
    // keep their existing defaults and the fixture already owns isolated settings.
    const auto captureTheme = qEnvironmentVariable("LITE_CAPTURE_THEME");
    if (!qEnvironmentVariableIsEmpty("LITE_UI_GALLERY")) {
        QVERIFY(captureTheme == QStringLiteral("light") || captureTheme == QStringLiteral("dark"));
        options->appearance()->themeId = ThemeIds::defaultThemeId();
        options->appearance()->themeMode = captureTheme;
    }
    context = std::make_unique<AppContext>(std::move(options), AppHostMode::Gui);
    context->initializeAudioSystem();
    // Close the fixture-owned stream so playback failure is independent of host devices.
    if (auto *device = AudioSystem::outputSystem()->context()->device()) {
        device->stop();
        device->close();
        QVERIFY(!device->isOpen());
        QVERIFY(!device->isStarted());
    }
    QVERIFY(!QGuiApplication::modalWindow());
    const auto initialThemeMode = qEnvironmentVariableIsEmpty("LITE_UI_GALLERY")
                                      ? ThemeIds::defaultThemeMode()
                                      : captureTheme;
    QVERIFY2(ThemeManager::instance()->initialize(ThemeIds::defaultThemeId(), initialThemeMode),
             qPrintable(ThemeLoader::lastError()));
    packageManager->initialize(context->m_appOptions->general()->packageSearchPaths);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
                              10000);
    savedClipboard = std::make_unique<TestSupport::ClipboardSnapshot>();
}

void ApplicationGuiTests::init() {
    QString error;
    QVERIFY2(context->initializeDefaultDocument(&error), qPrintable(error));
    historyManager->reset();
    // EditorViewController is shared by every window fixture in this process.
    // Restore the editable baseline so tests with standalone editor windows do
    // not inherit the read-only state left behind by an earlier window.
    editorViewController->setClipEditorReadOnly(false);
    editorViewController->setActiveRegion(EditorViewGlobal::Region::TrackPanel);
}

void ApplicationGuiTests::publicPlaybackDeviceFailureDoesNotOpenAModalDialog() {
    auto &runtime = *context->m_coreRuntime;
    const auto *device = AudioSystem::outputSystem()->context()->device();
    QVERIFY(!device || !device->isOpen());
    const auto before = runtime.playback().getPlayback(runtime.documentVersion().documentId);
    QVERIFY(before);
    QVERIFY(before.get().playable);
    QCOMPARE(before.get().state, Automation::PlaybackState::Stopped);
    bool dialogShown = false;
    QTimer dismissUnexpectedDialog;
    connect(&dismissUnexpectedDialog, &QTimer::timeout, this, [&] {
        if (auto *dialog = QGuiApplication::modalWindow()) {
            dialogShown = true;
            dialog->close();
        }
    });
    dismissUnexpectedDialog.start(10);
    auto command = commandContext();
    command.source = Automation::InvocationSource::PublicMcp;
    const auto result = runtime.playback().play(command);
    dismissUnexpectedDialog.stop();
    QVERIFY(!dialogShown);
    QVERIFY(!result);
    QCOMPARE(result.getError().code, Automation::AutomationErrorCode::HostCapabilityUnavailable);
    const auto after = runtime.playback().getPlayback(runtime.documentVersion().documentId);
    QVERIFY(after);
    QCOMPARE(after.get().state, before.get().state);
    QCOMPARE(after.get().position, before.get().position);
    QCOMPARE(after.get().lastPosition, before.get().lastPosition);
    QCOMPARE(after.get().document, before.get().document);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::cleanup() {
    if (pianoWindow) {
        pianoWindow->view().setDataContext(nullptr);
        pianoWindow.reset();
    }
    clipController->setClip(nullptr);
    singingClip = nullptr;
}

void ApplicationGuiTests::cleanupTestCase() {
    savedClipboard.reset();
    if (context) {
        context.reset();
    }
    if (dataRootInstalled) {
        if (previousDataRoot.isEmpty())
            qunsetenv("DSEL_TEST_DATA_ROOT");
        else
            qputenv("DSEL_TEST_DATA_ROOT", previousDataRoot);
    }
#ifdef Q_OS_WIN
    if (comInitialized) {
        CoUninitialize();
        comInitialized = false;
    }
#endif
}

Automation::CommandContext ApplicationGuiTests::commandContext() const {
    return {.expected = context->m_coreRuntime->documentVersion(),
            .source = Automation::InvocationSource::Test};
}

#include "Bootstrap/EditorApplication.h"

int main(int argc, char **argv) {
    ApplicationLocale::initialize();
    AppEnvironment::configureGuiPlatform();
    EditorApplication application(argc, argv);
    ApplicationGuiTests tests;
    return QTest::qExec(&tests, argc, argv);
}
