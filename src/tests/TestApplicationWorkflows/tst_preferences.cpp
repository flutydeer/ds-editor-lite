#include "tst_application_workflows.h"
#include "../TestSupport/FileWriteBlocker.h"

#include "Automation/AppOptionsAutomationAdapter.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Model/AppOptions/AppOptions.h"

#include <lite/PackageManager/PackageManager.h>
#include <lite/Support/JsonUtils.h>
#include <lite/Tasking/TaskManager.h>

#include <QHash>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

#include <algorithm>

namespace {
    class ObservableOptions final : public AppOptions {
    public:
        using AppOptions::AppOptions;

        int subscribers() const {
            return receivers(SIGNAL(optionsChanged(AppOptionsGlobal::Option)));
        }
    };

    class FailingSaveFile final : public QSaveFile {
    public:
        FailingSaveFile(const QString &path, bool shortWrite)
            : QSaveFile(path), m_shortWrite(shortWrite) {
        }

    protected:
        qint64 writeData(const char *data, qint64 size) override {
            if (m_shortWrite)
                return QSaveFile::writeData(data, size - 1);
            const auto written = QSaveFile::writeData(data, size);
            cancelWriting();
            return written;
        }

    private:
        bool m_shortWrite;
    };

    QByteArray readBytes(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }
}

void ApplicationWorkflowTests::jsonWriteFailurePreservesPreviousFile_data() {
    QTest::addColumn<bool>("shortWrite");
    QTest::newRow("short-write") << true;
    QTest::newRow("commit-canceled-after-full-write") << false;
}

void ApplicationWorkflowTests::jsonWriteFailurePreservesPreviousFile() {
    QFETCH(bool, shortWrite);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.json"));
    QVERIFY(JsonUtils::save(path, {
                                      {"value", 1}
    }));
    const auto original = readBytes(path);
    QVERIFY(!original.isEmpty());
    {
        FailingSaveFile file(path, shortWrite);
        QVERIFY(!JsonUtils::save(file, {
                                           {"value", 2}
        }));
    }
    QCOMPARE(readBytes(path), original);
    QVERIFY(JsonUtils::save(path, {
                                      {"value", 3}
    }));
    QCOMPARE(QJsonDocument::fromJson(readBytes(path)).object().value("value").toInt(), 3);
}

void ApplicationWorkflowTests::unreadablePreferencesRemainProtectedUntilRestart_data() {
    using Status = AppOptions::LoadStatus;
    QTest::addColumn<QByteArray>("source");
    QTest::addColumn<int>("status");
    QTest::newRow("unreadable") << QByteArray{} << int(Status::Unreadable);
    QTest::newRow("truncated") << QByteArray(R"({"general":)") << int(Status::Invalid);
    QTest::newRow("non-object") << QByteArray("[]") << int(Status::Invalid);
    QTest::newRow("invalid-section")
        << QByteArray(R"({"automation":false})") << int(Status::Invalid);
    QTest::newRow("invalid-version")
        << QByteArray(R"({"schemaVersion":"bad"})") << int(Status::Invalid);
    QTest::newRow("future-version")
        << QByteArray(R"({"schemaVersion":2,"automation":{"rpcEnabled":true}})")
        << int(Status::UnsupportedVersion);
}

void ApplicationWorkflowTests::unreadablePreferencesRemainProtectedUntilRestart() {
    QFETCH(QByteArray, source);
    QFETCH(int, status);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("appConfig.json"));
    if (source.isNull()) {
        QVERIFY(QDir().mkdir(path));
    } else {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(source), source.size());
    }
    {
        AppOptions options(path);
        QCOMPARE(int(options.loadStatus()), status);
        QVERIFY(options.isReadOnly());
        QVERIFY(!options.automation()->rpcEnabled);
        QSignalSpy notifications(&options, &AppOptions::optionsChanged);
        options.automation()->rpcEnabled = true;
        QVERIFY(!options.saveAndNotify(AppOptionsGlobal::Automation));
        QVERIFY(!options.automation()->rpcEnabled);
        options.window()->setMainWindowGeometry("geometry");
        QVERIFY(!options.saveAndNotify(AppOptionsGlobal::Window));
        QVERIFY(options.window()->mainWindowGeometry().isEmpty());
        QVERIFY(notifications.isEmpty());
    }
    if (source.isNull())
        QVERIFY(QDir().rmdir(path));
    else {
        QCOMPARE(readBytes(path), source);
        QVERIFY(QFile::rename(path, path + QStringLiteral(".bak")));
    }
    AppOptions recovered(path);
    QCOMPARE(recovered.loadStatus(), AppOptions::LoadStatus::Missing);
    QVERIFY(!recovered.isReadOnly());
    AppOptions reopened(path);
    QCOMPARE(reopened.loadStatus(), AppOptions::LoadStatus::Loaded);
    QCOMPARE(reopened.automation()->controlPort, recovered.automation()->controlPort);
}

void ApplicationWorkflowTests::legacyPreferencesKeepGeneratedPortAcrossRestarts() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("appConfig.json"));
    QJsonObject automation{
        {"mcpEnabled",   false               },
        {"otherSetting", QJsonArray{"custom"}}
    };
    QJsonObject legacy{
        {"automation", automation},
        {"otherGroup", 42        }
    };
    QVERIFY(JsonUtils::save(path, legacy));
    quint16 generatedPort = 0;
    {
        AppOptions first(path);
        generatedPort = first.automation()->controlPort;
        QVERIFY(generatedPort >= AutomationOption::kRandomControlPortMinimum);
    }
    automation.insert("controlPort", int(generatedPort));
    legacy.insert("automation", automation);
    const auto migrated = readBytes(path);
    QCOMPARE(QJsonDocument::fromJson(migrated).object(), legacy);
    AppOptions restarted(path);
    QCOMPARE(restarted.automation()->controlPort, generatedPort);
    QCOMPARE(readBytes(path), migrated);
}

void ApplicationWorkflowTests::legacyThemeSurvivesUnrelatedPreferenceSave() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("appConfig.json"));
    const QJsonObject legacy{
        {"appearance", QJsonObject{{"themeId", "dark"}, {"extension", 42}}},
        {"automation", QJsonObject{{"controlPort", 23456}}},
    };
    QVERIFY(JsonUtils::save(path, legacy));
    {
        AppOptions options(path);
        QCOMPARE(options.appearance()->themeId, QStringLiteral("lite"));
        QCOMPARE(options.appearance()->themeMode, QStringLiteral("dark"));
        options.general()->uiLanguage = QStringLiteral("zh_CN");
        QVERIFY(options.saveAndNotify(AppOptionsGlobal::General));
    }
    AppOptions reopened(path);
    QCOMPARE(reopened.appearance()->themeId, QStringLiteral("lite"));
    QCOMPARE(reopened.appearance()->themeMode, QStringLiteral("dark"));
    const auto saved = QJsonDocument::fromJson(readBytes(path)).object();
    QCOMPARE(saved.value("appearance").toObject().value("extension").toInt(), 42);
}

void ApplicationWorkflowTests::preferencesPreserveExtensionsAndPublishOnlyCommittedChanges() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("appConfig.json"));
    const QJsonObject extension{
        {"feature", QJsonArray{1, 2, "three"}}
    };
    const QJsonObject preset{
        {"formatSampleRate", 48000    },
        {"unknown",          extension}
    };
    const QJsonObject presets{
        {"delivery", preset}
    };
    const QJsonObject legacy{
        {"unknown",    extension                                                          },
        {"general",    QJsonObject{{"uiLanguage", "en_US"}, {"unknown", extension}}       },
        {"automation", QJsonObject{{"controlPort", 23456}, {"unknown", extension}}        },
        {"audio",      QJsonObject{{"audioExporterPresets", presets}}                     },
        {"window",     QJsonObject{{"mainWindowGeometry", "YWJj"}, {"unknown", extension}}},
    };
    QVERIFY(JsonUtils::save(path, legacy));
    const auto original = readBytes(path);
    ObservableOptions options(path);
    QCOMPARE(readBytes(path), original);
    QCOMPARE(options.window()->mainWindowGeometry(), QByteArray("abc"));
    const auto services = Automation::createAppOptionsAutomationServices(&options);
    const auto subscribers = options.subscribers();
    {
        const auto temporary = Automation::createAppOptionsAutomationServices(&options);
        QCOMPARE(temporary.snapshot().general.uiLanguage, QStringLiteral("en_US"));
    }
    QCOMPARE(options.subscribers(), subscribers);
    auto target = services.snapshot().general;
    target.uiLanguage = QStringLiteral("zh_CN");
    QSignalSpy notifications(&options, &AppOptions::optionsChanged);
    TestSupport::FileWriteBlocker blocked(path);
    QVERIFY(blocked.block());
    QVERIFY(!services.applyGeneral(target));
    QCOMPARE(services.snapshot().general.uiLanguage, QStringLiteral("en_US"));
    QVERIFY(notifications.isEmpty());
    QVERIFY(blocked.restore());
    QCOMPARE(readBytes(path), original);
    QJsonObject published;
    connect(&options, &AppOptions::optionsChanged, &options,
            [&] { published = QJsonDocument::fromJson(readBytes(path)).object(); });
    QVERIFY(services.applyGeneral(target));
    QCOMPARE(notifications.size(), 1);
    QCOMPARE(published.value("general").toObject().value("uiLanguage").toString(),
             QStringLiteral("zh_CN"));
    options.window()->setMainWindowGeometry({});
    QVERIFY(options.saveAndNotify(AppOptionsGlobal::Window));
    QCOMPARE(published.value("unknown").toObject(), extension);
    for (const auto key : {"general", "automation", "window"})
        QCOMPARE(published.value(key).toObject().value("unknown").toObject(), extension);
    QVERIFY(!published.value("window").toObject().contains("mainWindowGeometry"));
    auto audio = services.snapshot().audio;
    audio.deviceGain = 0.375;
    QVERIFY(services.applyAudio(audio));
    const auto storedPresets = published.value("audio").toObject().value("audioExporterPresets");
    QCOMPARE(storedPresets.toObject().value("delivery").toObject().value("unknown").toObject(),
             extension);
    AppOptions reopened(path);
    QCOMPARE(reopened.general()->uiLanguage, QStringLiteral("zh_CN"));
    QCOMPARE(reopened.automation()->controlPort, 23456);
    QVERIFY(reopened.window()->mainWindowGeometry().isEmpty());

    // A second writer must not replace an externally modified configuration.
    reopened.automation()->controlPort = 23457;
    QVERIFY(reopened.saveAndNotify(AppOptionsGlobal::Automation));
    const auto newer = readBytes(path);
    notifications.clear();
    options.automation()->controlPort = 23458;
    QVERIFY(!options.saveAndNotify(AppOptionsGlobal::Automation));
    QCOMPARE(options.automation()->controlPort, 23456);
    QVERIFY(notifications.isEmpty());
    QCOMPARE(readBytes(path), newer);
}

void ApplicationWorkflowTests::speakerMixPresetEditsPreserveExtensionFields() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("appConfig.json"));
    const QJsonObject left{
        {"id",           "left"},
        {"name",         "Left"},
        {"futureSource", 10    }
    };
    const QJsonObject right{
        {"id",           "right"},
        {"name",         "Right"},
        {"futureSource", 20     }
    };
    const QJsonObject untouched{
        {"id",             "first"                },
        {"name",           "Keep"                 },
        {"packageId",      "package"              },
        {"singerId",       "singer"               },
        {"packageVersion", "1.0.0"                },
        {"fixedWeights",   QJsonArray{0.25}       },
        {"sources",        QJsonArray{left, right}},
        {"futurePreset",   QJsonArray{1, 2}       }
    };
    auto renamed = untouched;
    renamed.insert("id", "second");
    renamed.insert("name", "Before");
    renamed.insert("futurePreset", 42);
    const QJsonObject root{
        {"schemaVersion",    1                             },
        {"presets",          QJsonArray{untouched, renamed}},
        {"futureCollection", true                          }
    };
    QVERIFY(JsonUtils::save(path, {
                                      {"general", QJsonObject{{"speakerMixPresets", root}}}
    }));
    AppOptions options(path);
    Automation::PresetAutomationFacade facade(
        runtime().dispatcher(), Automation::createAppOptionsPresetAutomationServices(&options));
    const auto presets = facade.getSpeakerMixPresets();
    QVERIFY(presets);
    const auto found = std::find_if(presets.get().cbegin(), presets.get().cend(),
                                    [](const auto &p) { return p.id == QStringLiteral("second"); });
    QVERIFY(found != presets.get().cend());
    auto edit = *found;
    edit.name = QStringLiteral("After");
    QVERIFY(facade.saveSpeakerMixPreset({}, edit));
    AppOptions reopened(path);
    const auto saved = reopened.general()->speakerMixPresets.toObject();
    QVERIFY(saved.value("futureCollection").toBool());
    const auto items = saved.value("presets").toArray();
    QHash<QString, QJsonObject> byId;
    for (const auto &item : items)
        byId.insert(item.toObject().value("id").toString(), item.toObject());
    QCOMPARE(byId.value("first"), untouched);
    const auto changed = byId.value("second");
    QCOMPARE(changed.value("name").toString(), edit.name);
    QCOMPARE(changed.value("futurePreset").toInt(), 42);
    QCOMPARE(changed.value("sources").toArray(), (QJsonArray{left, right}));
}

void ApplicationWorkflowTests::documentsShareEffectiveSettingsAndPackageRootsUntilRestart() {
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto initial = runtime().settings().getSettings();
    QVERIFY(initial);
    const auto &original = initial.get();
    const auto before = runtime().settings().queryPublicSettings({});
    QVERIFY(before && before.get().packageSearchPaths && before.get().computeDevice &&
            before.get().render);
    const auto originalPackages = packageManager->installedPackages().successfulPackages;
    QVERIFY(!originalPackages.isEmpty());
    const auto restore = qScopeGuard([&] {
        QVERIFY(runtime().settings().updateGeneral({}, original.general));
        QVERIFY(runtime().settings().updateInference({}, original.inference));
    });
    auto general = original.general;
    general.packageSearchPaths = {dataRoot.filePath(QStringLiteral("next-start-missing"))};
    auto inference = original.inference;
    inference.executionProvider = QStringLiteral("DirectML");
    inference.selectedGpuIndex = 27;
    inference.selectedGpuId = QStringLiteral("next-start-device");
    inference.runVocoderOnCpu = !original.inference.runVocoderOnCpu;
    inference.samplingSteps = 33;
    QVERIFY(runtime().settings().updateGeneral({}, general));
    QVERIFY(runtime().settings().updateInference({}, inference));
    const auto host = Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                                     context->m_synthrtEngine);
    const auto capabilities =
        host.inferenceCapabilities(runtime().documentVersion().documentId, {});
    QVERIFY(capabilities);
    const auto reported = capabilities.get().toObject();
    const auto providers = reported.value("providers").toArray();
    QVERIFY(!providers.isEmpty());
    QCOMPARE(providers.first().toObject().value("id").toString(),
             before.get().computeDevice->effective.executionProvider);
    QVERIFY(reported.value("devices").toArray().isEmpty());
    const auto check = [&](Automation::CoreRuntime &document) {
        const auto query = document.settings().queryPublicSettings({});
        QVERIFY(query && query.get().packageSearchPaths && query.get().computeDevice &&
                query.get().render);
        const auto &settings = query.get();
        QCOMPARE(settings.packageSearchPaths->configured, general.packageSearchPaths);
        QCOMPARE(settings.packageSearchPaths->effective,
                 before.get().packageSearchPaths->effective);
        QVERIFY(settings.packageSearchPaths->restartRequired);
        QCOMPARE(settings.computeDevice->configured.gpuId, inference.selectedGpuId);
        QCOMPARE(settings.computeDevice->effective, before.get().computeDevice->effective);
        for (const auto field : {"execution_provider", "gpu_id", "gpu_index"})
            QVERIFY(settings.computeDevice->restartRequiredFields.contains(field));
        QCOMPARE(settings.render->effective.runVocoderOnCpu,
                 before.get().render->effective.runVocoderOnCpu);
        QCOMPARE(settings.render->effective.samplingSteps, inference.samplingSteps);
        QCOMPARE(settings.render->restartRequiredFields,
                 QStringList{QStringLiteral("run_vocoder_on_cpu")});
    };
    check(runtime());
    {
        AppContext other(*context);
        const SingletonRegistry::Scope scope(other.services());
        check(*other.m_coreRuntime);
        auto packages = std::make_shared<std::optional<int>>();
        const auto accepted = other.m_coreRuntime->packages().refreshPackages(
            {.source = Automation::InvocationSource::InternalAutomation},
            [packages](auto result) { *packages = result ? result.get().packages : -1; });
        QVERIFY(accepted);
        QTRY_VERIFY_WITH_TIMEOUT(packages->has_value(), 10000);
        QCOMPARE(packages->value(), originalPackages.size());
        QCOMPARE(packageManager->installedPackages().successfulPackages, originalPackages);
    }
    inference.samplingSteps = 37;
    QVERIFY(runtime().settings().updateInference({}, inference));
    {
        AppContext later(*context);
        const SingletonRegistry::Scope scope(later.services());
        check(*later.m_coreRuntime);
    }
    AppOptions restarted;
    const auto reloaded =
        Automation::createAppOptionsAutomationServices(&restarted).publicSnapshot();
    QCOMPARE(reloaded.packageSearchPaths->effective, general.packageSearchPaths);
    QVERIFY(!reloaded.packageSearchPaths->restartRequired);
    QCOMPARE(reloaded.computeDevice->effective.gpuId, inference.selectedGpuId);
    QVERIFY(reloaded.computeDevice->restartRequiredFields.isEmpty());
    QCOMPARE(reloaded.render->effective.runVocoderOnCpu, inference.runVocoderOnCpu);
    QVERIFY(reloaded.render->restartRequiredFields.isEmpty());
    const auto restored = runtime().settings().updateRender(
        {}, {.runVocoderOnCpu = before.get().render->effective.runVocoderOnCpu});
    QVERIFY(restored && restored.get().changed && !restored.get().restartRequired);
    const auto restoredDevice = runtime().settings().updateComputeDevice(
        {}, {.executionProvider = before.get().computeDevice->effective.executionProvider,
             .gpuIndex = before.get().computeDevice->effective.gpuIndex,
             .gpuId = before.get().computeDevice->effective.gpuId});
    QVERIFY(restoredDevice && restoredDevice.get().changed);
    QVERIFY(!restoredDevice.get().restartRequired);
}
