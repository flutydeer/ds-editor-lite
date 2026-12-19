#include "tst_application_gui.h"
#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/InferencePage.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "UI/Dialogs/Base/RestartDialog.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Support/JsonUtils.h>

#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJSValue>
#include <QJsonObject>
#include <QKeySequence>
#include "UI/Utils/QuickMenu.h"
#include <QLocale>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStyleHints>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;
using TestSupport::deferRestart;
using TestSupport::restartPrompt;
using TestSupport::readSavedOptions;

void ApplicationGuiTests::inferenceProviderSelectionDetectsDevicesAndDefersRestart() {
    auto &runtime = *context->m_coreRuntime;
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto restore = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateInference({}, snapshot.get().inference)); });
    const auto before = TestSupport::projectSnapshot(*context->m_appModel);
    const auto version = runtime.documentVersion();
    const auto effective = ExecutionProviderUtils::effective();
    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *provider = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceExecutionProvider"));
    auto *devices = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceDevice"));
    QVERIFY(provider && devices);
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));
    const auto publicSettings =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicSettings && publicSettings.get().computeDevice);
    const auto &candidates = publicSettings.get().computeDevice->providerCandidates;
    QString gpuProvider;
    for (const auto option : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        const auto name = ExecutionProviderUtils::toString(option);
        const auto available = ExecutionProviderUtils::availableInBuild(option);
        const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
                                            [&](const auto &value) { return value.id == name; });
        QVERIFY(candidate != candidates.cend());
        QCOMPARE(candidate->available, available);
        QCOMPARE(TestSupport::settingIndex(provider, name) >= 0, available);
        if (available) {
            if (gpuProvider.isEmpty())
                gpuProvider = name;
        } else {
            QVERIFY(!candidate->unavailableReason.isEmpty());
            const auto rejected =
                runtime.settings().updateComputeDevice({}, {.executionProvider = name});
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::InvalidArgument);
            QCOMPARE(rejected.getError().fieldPath, QStringLiteral("execution_provider"));
            const auto unchanged = runtime.settings().getSettings();
            QVERIFY(unchanged);
            QCOMPARE(unchanged.get(), snapshot.get());
        }
    }
    const auto chooseProvider = [&](const QString &name) {
        TestSupport::chooseSetting(panel, provider, TestSupport::settingIndex(provider, name));
        deferRestart(panel);
    };
    if (!gpuProvider.isEmpty()) {
        chooseProvider(gpuProvider);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY_WITH_TIMEOUT(
            devices->isEnabled() || provider->property("displayText").toString() == QStringLiteral("CPU"), 10000);
        if (devices->isEnabled()) {
            TestSupport::chooseSetting(panel, devices, 1);
            if (QTest::currentTestFailed())
                return;
            QVERIFY(!appOptions->inference()->selectedGpuId.isEmpty());
            QVERIFY(appOptions->inference()->selectedGpuIndex >= 0);
            AppOptions persisted;
            QCOMPARE(persisted.inference()->selectedGpuId, appOptions->inference()->selectedGpuId);
            TestSupport::chooseSetting(panel, devices, 0);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
            QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
            chooseProvider(QStringLiteral("CPU"));
            if (QTest::currentTestFailed())
                return;
        }
    }
    QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
    QVERIFY(!devices->isVisible() || !devices->isEnabled());
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, QStringLiteral("CPU"));
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), before);
    QCOMPARE(runtime.documentVersion(), version);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies_data() {
    QTest::addColumn<bool>("noUsableDevices");
    QTest::addColumn<bool>("switchToCpu");
    QTest::newRow("filter-and-restore-selected-id") << false << false;
    QTest::newRow("no-usable-device-falls-back-to-cpu") << true << false;
    QTest::newRow("ignore-gpu-result-after-selecting-cpu") << false << true;
}

void ApplicationGuiTests::gpuDetectionFiltersDevicesAndDiscardsStaleReplies() {
    QFETCH(bool, noUsableDevices);
    QFETCH(bool, switchToCpu);
    QString gpuProvider;
    for (const auto provider : {ExecutionProvider::DirectML, ExecutionProvider::Cuda}) {
        if (ExecutionProviderUtils::availableInBuild(provider)) {
            gpuProvider = ExecutionProviderUtils::toString(provider);
            break;
        }
    }
    if (gpuProvider.isEmpty())
        QSKIP("This build has no GPU execution provider for the device selection page");

    auto &runtime = *context->m_coreRuntime;
    const auto original = runtime.settings().getSettings();
    QVERIFY(original);
    const auto version = runtime.documentVersion();
    const auto document = TestSupport::projectSnapshot(*context->m_appModel);
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore =
        runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
    QVERIFY(publicBefore && publicBefore.get().computeDevice);
    const auto effectiveDevice = publicBefore.get().computeDevice->effective;
    const auto verifyDeferredDevice = [&](const GpuInfo &gpu) {
        const auto current =
            runtime.settings().queryPublicSettings({QStringLiteral("compute_device")});
        QVERIFY(current && current.get().computeDevice);
        const auto &device = *current.get().computeDevice;
        QCOMPARE(device.configured.executionProvider, gpuProvider);
        QCOMPARE(device.configured.gpuIndex, gpu.index);
        QCOMPARE(device.configured.gpuId, gpu.deviceId);
        QCOMPARE(device.effective, effectiveDevice);
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("execution_provider")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_index")));
        QVERIFY(device.restartRequiredFields.contains(QStringLiteral("gpu_id")));
    };
    const auto *undo = historyManager->nextUndoEntry();
    const auto low = GpuInfo{3, QStringLiteral("Low-memory test device"),
                             QStringLiteral("55556666"), 512ULL * 1024 * 1024};
    const auto selected = GpuInfo{27, QStringLiteral("Selected test device"),
                                  QStringLiteral("11112222"), 16ULL * 1024 * 1024 * 1024};
    const auto alternate = GpuInfo{12, QStringLiteral("Alternate test device"),
                                   QStringLiteral("33334444"), 8ULL * 1024 * 1024 * 1024};
    const QList<GpuInfo> listed =
        noUsableDevices ? QList<GpuInfo>{low} : QList<GpuInfo>{low, alternate, selected};
    QSemaphore entered;
    QSemaphore release;
    QString requestedProvider;
    std::unique_ptr<AppOptionsDialog> page;
    const auto cleanup = qScopeGuard([&] {
        release.release();
        QThreadPool::globalInstance()->waitForDone();
        if (page)
            page->close();
        page.reset();
        QVERIFY(runtime.settings().updateInference({}, original.get().inference));
    });
    auto configured = original.get().inference;
    configured.executionProvider = QStringLiteral("CPU");
    configured.selectedGpuId = selected.deviceId;
    configured.selectedGpuIndex = 99;
    QVERIFY(runtime.settings().updateInference({}, configured));
    const auto detect = [&](const QString &provider) {
        requestedProvider = provider;
        entered.release();
        release.acquire();
        return listed;
    };
    page = std::make_unique<AppOptionsDialog>(nullptr, OptionPageInputs{.gpuDetector = detect});
    openOptionsPage(*page, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    auto *provider = TestSupport::settingsItem(page->bodyItem(), QStringLiteral("inferenceExecutionProvider"));
    auto *devices = TestSupport::settingsItem(page->bodyItem(), QStringLiteral("inferenceDevice"));
    QVERIFY(provider && devices);
    QFutureWatcher<QList<GpuInfo>> *watcher = nullptr;
    for (auto *candidate : page->findChildren<QFutureWatcherBase *>()) {
        if (auto *gpuWatcher = dynamic_cast<QFutureWatcher<QList<GpuInfo>> *>(candidate))
            watcher = gpuWatcher;
    }
    QVERIFY(watcher);
    QSignalSpy delivered(watcher, &QFutureWatcherBase::finished);
    QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));

    TestSupport::chooseSetting(*page, provider, TestSupport::settingIndex(provider, gpuProvider));
    deferRestart(*page);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE_WITH_TIMEOUT(entered.available(), 1, 10000);
    entered.acquire();
    QCOMPARE(requestedProvider, gpuProvider);
    QCOMPARE(provider->property("displayText").toString(), gpuProvider);
    QVERIFY(!devices->isEnabled());
    if (switchToCpu) {

        TestSupport::chooseSetting(*page, provider, TestSupport::settingIndex(provider, QStringLiteral("CPU")));
        deferRestart(*page);
        if (QTest::currentTestFailed())
            return;
    }
    release.release();
    QTRY_COMPARE_WITH_TIMEOUT(delivered.size(), 1, 10000);
    if (switchToCpu || noUsableDevices) {
        QCOMPARE(provider->property("displayText").toString(), QStringLiteral("CPU"));
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        QVERIFY(!devices->isEnabled());
        if (switchToCpu)
            QVERIFY(!devices->isVisible());
    } else {
        QVERIFY(devices->isEnabled());
        QCOMPARE(devices->property("selectedValue").toString(), selected.deviceId);
        QVERIFY(devices->property("displayText").toString().contains(selected.description));
        int alternateIndex = -1;
        for (int index = 0; index < devices->property("count").toInt(); ++index) {
            const auto id = TestSupport::settingValueAt(devices, index).toString();
            QVERIFY(id != low.deviceId);
            if (id == alternate.deviceId)
                alternateIndex = index;
        }
        QVERIFY(alternateIndex >= 0);

        const auto retainedDevice = runtime.settings().getSettings();
        QVERIFY(retainedDevice);
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());
        TestSupport::chooseSetting(*page, devices, alternateIndex);
        const auto afterDeviceFailure = runtime.settings().getSettings();
        QVERIFY(afterDeviceFailure);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuId,
                 retainedDevice.get().inference.selectedGpuId);
        QCOMPARE(afterDeviceFailure.get().inference.selectedGpuIndex,
                 retainedDevice.get().inference.selectedGpuIndex);
        QCOMPARE(devices->property("selectedValue").toString(), selected.deviceId);
        QCOMPARE(runtime.documentVersion(), version);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
        QVERIFY(writeFailure.restore());
        TestSupport::chooseSetting(*page, devices, alternateIndex);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(appOptions->inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(appOptions->inference()->selectedGpuIndex, alternate.index);
        verifyDeferredDevice(alternate);
        if (QTest::currentTestFailed())
            return;
        AppOptions persisted;
        QCOMPARE(persisted.inference()->selectedGpuId, alternate.deviceId);
        QCOMPARE(persisted.inference()->selectedGpuIndex, alternate.index);
        TestSupport::chooseSetting(*page, devices, 0);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(appOptions->inference()->selectedGpuId.isEmpty());
        QCOMPARE(appOptions->inference()->selectedGpuIndex, -1);
    }
    AppOptions persisted;
    QCOMPARE(persisted.inference()->executionProvider, provider->property("displayText").toString());
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), version);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), document);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
}

void ApplicationGuiTests::inferenceInputsPersistAcrossReopening() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    auto &runtime = *context->m_coreRuntime;
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto snapshot = runtime.settings().getSettings();
    QVERIFY(snapshot);
    const auto original = snapshot.get().inference;
    const auto restore = qScopeGuard([&] { runtime.settings().updateInference({}, original); });
    const auto steps = original.samplingSteps == 37 ? 23 : 37;
    const auto autoStart = !original.autoStartInference;
    const auto cpuVocoder = !original.runVocoderOnCpu;
    const auto effective = ExecutionProviderUtils::effective();
    const auto publicBefore = runtime.settings().queryPublicSettings({QStringLiteral("render")});
    QVERIFY(publicBefore && publicBefore.get().render);
    const auto effectiveRender = publicBefore.get().render->effective;
    const auto verifyDeferredRender = [&] {
        const auto current = runtime.settings().queryPublicSettings({QStringLiteral("render")});
        QVERIFY(current && current.get().render);
        const auto &render = *current.get().render;
        QCOMPARE(render.configured.samplingSteps, steps);
        QCOMPARE(render.effective.samplingSteps, steps);
        QCOMPARE(render.configured.autoStartInference, autoStart);
        QCOMPARE(render.effective.autoStartInference, autoStart);
        QCOMPARE(render.configured.runVocoderOnCpu, cpuVocoder);
        QCOMPARE(render.effective.runVocoderOnCpu, effectiveRender.runVocoderOnCpu);
        QCOMPARE(render.restartRequiredFields, QStringList{QStringLiteral("run_vocoder_on_cpu")});
    };

    {
        AppOptionsDialog panel;
        openOptionsPage(panel, AppOptionsGlobal::Inference);
        if (QTest::currentTestFailed())
            return;
        auto *sampling = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceSamplingStepsEdit"));
        auto *automatic = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceAutoStart"));
        auto *vocoder = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceRunVocoderOnCpu"));
        QVERIFY(sampling);
        QVERIFY(automatic);
        QVERIFY(vocoder);
        QCOMPARE(appOptions->inference()->executionProvider, QStringLiteral("CPU"));
        TestSupport::FileWriteBlocker writeFailure(appOptions->configPath());
        QVERIFY(writeFailure.block());

        TestSupport::clickSetting(panel, automatic);
        const auto afterFailure = runtime.settings().getSettings();
        QVERIFY(afterFailure);
        QCOMPARE(afterFailure.get().inference.autoStartInference, original.autoStartInference);
        QCOMPARE(automatic->property("checked").toBool(), original.autoStartInference);

        TestSupport::clickSetting(panel, vocoder);
        QCOMPARE(vocoder->property("checked").toBool(), original.runVocoderOnCpu);
        QVERIFY(!restartPrompt(panel));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
        QVERIFY(writeFailure.restore());

        TestSupport::clickSetting(panel, sampling);
        QTRY_VERIFY(sampling->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QGuiApplication::clipboard()->clear();
        TestSupport::clickTextEditAction(
            *sampling, QCoreApplication::translate("QLineEdit", "&Copy").remove(u'&'));
        QCOMPARE(QGuiApplication::clipboard()->text(), QLocale().toString(original.samplingSteps));
        QTRY_VERIFY(sampling->hasActiveFocus());
        QTest::keySequence(&panel, QKeySequence::SelectAll);
        QTest::keyClick(&panel, Qt::Key_Backspace);
        QCOMPARE(sampling->property("text").toString(), QString{});
        const auto whileTyping = runtime.settings().getSettings();
        QVERIFY(whileTyping);
        QCOMPARE(whileTyping.get().inference.samplingSteps, original.samplingSteps);
        QGuiApplication::clipboard()->setText(QLocale().toString(steps));
        TestSupport::clickTextEditAction(
            *sampling, QCoreApplication::translate("QLineEdit", "&Paste").remove(u'&'));
        QCOMPARE(sampling->property("text").toString(), QLocale().toString(steps));
        QTest::keyClick(&panel, Qt::Key_Tab);

        TestSupport::clickSetting(panel, automatic);
        QCOMPARE(automatic->property("checked").toBool(), autoStart);

        TestSupport::clickSetting(panel, vocoder);
        deferRestart(panel);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(vocoder->property("checked").toBool(), cpuVocoder);

        const auto changed = runtime.settings().getSettings();
        QVERIFY(changed);
        QCOMPARE(changed.get().inference.samplingSteps, steps);
        QCOMPARE(changed.get().inference.autoStartInference, autoStart);
        QCOMPARE(changed.get().inference.runVocoderOnCpu, cpuVocoder);
        verifyDeferredRender();
        if (QTest::currentTestFailed())
            return;
        QJsonObject saved;
        readSavedOptions(saved);
        if (QTest::currentTestFailed())
            return;
        const auto inference = saved.value(QStringLiteral("inference")).toObject();
        QCOMPARE(inference.value(QStringLiteral("samplingSteps")).toInt(), steps);
        QCOMPARE(inference.value(QStringLiteral("autoStartInfer")).toBool(), autoStart);
        QCOMPARE(inference.value(QStringLiteral("runVocoderOnCpu")).toBool(), cpuVocoder);
        panel.close();
    }

    AppOptionsDialog reopened;
    openOptionsPage(reopened, AppOptionsGlobal::Inference);
    if (QTest::currentTestFailed())
        return;
    const auto *sampling = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceSamplingStepsEdit"));
    const auto *automatic = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceAutoStart"));
    const auto *vocoder = TestSupport::settingsItem(reopened.bodyItem(), QStringLiteral("inferenceRunVocoderOnCpu"));
    QVERIFY(sampling);
    QVERIFY(automatic);
    QVERIFY(vocoder);
    QCOMPARE(QLocale().toInt(sampling->property("text").toString()), steps);
    QCOMPARE(automatic->property("checked").toBool(), autoStart);
    QCOMPARE(vocoder->property("checked").toBool(), cpuVocoder);
    verifyDeferredRender();
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(ExecutionProviderUtils::effective(), effective);
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
