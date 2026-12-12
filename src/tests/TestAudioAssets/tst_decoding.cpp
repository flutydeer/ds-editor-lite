#include "tst_audio_assets.h"

#include "AppContext.h"
#include "Controller/AudioDecodingController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/DocumentWorkflow/IDocumentWorkflowUi.h"
#include "Controller/Tasks/DecodeAudioTask.h"
#include "Controller/Tasks/ResolveAudioPathTask.h"
#include "Modules/Audio/AudioContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Public/AdmissionController.h"
#include "Automation/Public/AutomationAccessPolicy.h"
#include "Automation/Public/AutomationFileGuard.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Bootstrap/AppEnvironment.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/ClipboardDataModel/ClipsInfo.h"
#include "Modules/Audio/AudioSystem.h"
#include "Modules/Audio/subsystem/OutputSystem.h"
#include "../TestSupport/RuntimeResourcesFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/ThreadPoolBarrier.h"
#include "../TestSupport/AudioBackendFixture.h"

#include <lite/Tasking/TaskManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/History/HistoryManager.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>

#include <QCoreApplication>
#include <QtTest>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QFile>
#include <QCryptographicHash>
#include <QPointer>
#include <QScopeGuard>
#include <QSemaphore>
#include <QThreadPool>

#include <TalcsDevice/AbstractOutputContext.h>
#include <TalcsDevice/AudioDevice.h>
#include <TalcsCore/MixerAudioSource.h>

#include <algorithm>
#include <atomic>
#include <memory>

namespace {
    std::unique_ptr<AppContext> applicationContext;
    std::unique_ptr<QTemporaryDir> applicationData;
    QByteArray previousDataRoot;
}

namespace {
    using namespace Automation;

    bool expect(const bool condition, const char *message) {
        return QTest::qVerify(condition, "task completion", message, __FILE__, __LINE__);
    }

    bool drainTasks() {
        QElapsedTimer timer;
        timer.start();
        do {
            QCoreApplication::processEvents();
            if (taskManager->tasks().isEmpty())
                return true;
            QThread::msleep(1);
        } while (timer.elapsed() < 10000);
        return expect(false, "audio resolution tasks must finish");
    }

    DocumentDraftDto missingAudioDocument(const QString &path) {
        auto document = DocumentAutomationFacade::newDocumentDraft(false);
        TrackDraftDto track;
        track.name = QStringLiteral("Audio");
        ClipDraftDto clip;
        clip.type = ClipDraftDto::Type::Audio;
        clip.properties.name = QStringLiteral("Missing audio");
        clip.properties.length = 480;
        clip.properties.clipLen = 480;
        clip.audioPath = path;
        track.clips.append(clip);
        document.tracks.append(track);
        return document;
    }

    class Fixture final {
    public:
        Fixture() {
            controller = applicationContext->m_audioDecodingController;
            controller->setGuiServices(
                nullptr, [this](const QString &message) { messages.append(message); });
            notificationConnection = QObject::connect(
                controller, &AudioDecodingController::resolveSessionFinished, controller,
                [this](const QList<int> &missing, const QList<int> &unconfirmed, int) {
                    notifications.append(missing + unconfirmed);
                });
        }

        ~Fixture() {
            taskManager->terminateAllTasks();
            taskManager->wait();
            drainTasks();
            QObject::disconnect(notificationConnection);
            controller->setGuiServices(nullptr, {});
            const auto reset = runtime().documents().commitNewDocument(
                command(InvocationSource::InternalAutomation),
                DocumentAutomationFacade::newDocumentDraft(false));
            QTest::qVerify(bool(reset), "document reset", "audio fixture must release its document",
                           __FILE__, __LINE__);
            drainTasks();
        }

        CoreRuntime &runtime() {
            return *applicationContext->m_coreRuntime;
        }

        AppModel &model() {
            return *applicationContext->m_appModel;
        }

        HistoryManager *history() {
            return applicationContext->m_historyManager;
        }

        CommandContext command(const InvocationSource source) {
            return {.expected = runtime().documentVersion(), .source = source};
        }

        AutomationResult<MutationResult> open(const InvocationSource source) {
            return openDocument(
                missingAudioDocument(directory.filePath(QStringLiteral("missing.wav"))), source);
        }

        AutomationResult<MutationResult> openDocument(const DocumentDraftDto &document,
                                                      const InvocationSource source,
                                                      const QString &path = {}) {
            auto context = command(source);
            const auto admitted = runtime().dispatcher().admitDocumentTask(context);
            if (!admitted)
                return admitted.getError();
            return runtime().documents().commitOpenedDocument(
                context, document,
                path.isEmpty() ? directory.filePath(QStringLiteral("project.dspx")) : path,
                QStringLiteral("project"), true);
        }

        AudioClip *firstAudioClip() {
            return qobject_cast<AudioClip *>(*model().tracks().first()->clips().begin());
        }

        QTemporaryDir directory;
        AudioDecodingController *controller = nullptr;
        QMetaObject::Connection notificationConnection;
        QList<QList<int>> notifications;
        QStringList messages;
    };

    class SaveDecisionUi final : public IDocumentWorkflowUi {
    public:
        WindowDialogs::Owner documentWorkflowOwner() override {
            return nullptr;
        }

        SaveDecision askDocumentSaveDecision() override {
            return decide();
        }

        QString chooseDocumentSavePath(const QString &) override {
            return {};
        }

        bool confirmOpenWithoutPackageMetadata() override {
            return false;
        }

        void showDocumentWorkflowError(const ProjectOperationError &error) override {
            errors.append(error);
        }

        void showDocumentWorkflowBusy() override {
            QTest::qFail("Unexpected overlapping document request", __FILE__, __LINE__);
        }

        std::function<SaveDecision()> decide;
        QList<ProjectOperationError> errors;
    };

}

void AudioAssetsTests::initTestCase() {
    applicationData = std::make_unique<QTemporaryDir>();
    QVERIFY(applicationData->isValid());
    previousDataRoot = qgetenv("DSEL_TEST_DATA_ROOT");
    qputenv("DSEL_TEST_DATA_ROOT", applicationData->path().toUtf8());
    QVERIFY(TestSupport::initializeApplicationResources());
    AppEnvironment::postInit(AppHostMode::Headless);
    auto options = std::make_unique<AppOptions>();
    options->general()->packageSearchPaths.clear();
    options->inference()->autoStartInfer = false;
    options->inference()->executionProvider = QStringLiteral("CPU");
    options->inference()->cacheDirectory = applicationData->filePath(QStringLiteral("cache"));
    applicationContext = std::make_unique<AppContext>(std::move(options), AppHostMode::Headless);
    if (auto *device = AudioSystem::outputSystem()->context()->device()) {
        device->stop();
        device->close();
    }
    AudioContext::instance()->preMixer()->close();
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
}

void AudioAssetsTests::cleanupTestCase() {
    applicationContext.reset();
    if (previousDataRoot.isNull())
        qunsetenv("DSEL_TEST_DATA_ROOT");
    else
        qputenv("DSEL_TEST_DATA_ROOT", previousDataRoot);
    applicationData.reset();
}

void AudioAssetsTests::openSources_data() {
    QTest::addColumn<int>("invocationSource");
    QTest::newRow("mcp") << int(InvocationSource::PublicMcp);
    QTest::newRow("json-rpc") << int(InvocationSource::PublicJsonRpc);
    QTest::newRow("internal") << int(InvocationSource::InternalAutomation);
    QTest::newRow("gui") << int(InvocationSource::TrustedGui);
}

void AudioAssetsTests::openSources() {
    QFETCH(int, invocationSource);
    const auto source = static_cast<InvocationSource>(invocationSource);

    Fixture fixture;
    QVERIFY2((fixture.directory.isValid()), "fixture directory must exist");

    fixture.notifications.clear();
    const auto opened = fixture.open(source);
    QVERIFY2((bool(opened)), "project open must commit");
    QVERIFY(drainTasks());
    QVERIFY2((fixture.firstAudioClip()->pathStatus() == AudioClip::PathStatus::Missing),
             "all callers must receive the missing audio status");
    QVERIFY2((fixture.notifications.size() == (source == InvocationSource::TrustedGui)),
             "only an interactive open may request the resource dialog");
    QVERIFY2(
        (fixture.runtime().documentVersion().revision == 0 && fixture.history()->isOnSavePoint()),
        "resource checks must preserve revision and save point");
}

void AudioAssetsTests::replacementBeforeDeferredStart() {
    Fixture fixture;
    const auto guiOpen = fixture.open(InvocationSource::TrustedGui);
    const auto publicOpen = fixture.open(InvocationSource::PublicMcp);
    QVERIFY2((guiOpen && publicOpen), "both replacement requests must commit");
    QVERIFY(drainTasks());
    QVERIFY2((fixture.notifications.isEmpty() &&
              fixture.firstAudioClip()->pathStatus() == AudioClip::PathStatus::Missing),
             "a superseded GUI load must not prompt for the new automation document");
}

void AudioAssetsTests::mixedImportSources() {
    Fixture fixture;
    const auto opened = fixture.open(InvocationSource::PublicMcp);
    QVERIFY2((bool(opened)), "the import target must open");
    QVERIFY(drainTasks());
    for (const auto source : {InvocationSource::PublicJsonRpc, InvocationSource::TrustedGui}) {
        const auto imported = fixture.runtime().documents().commitImportedDocument(
            fixture.command(source),
            missingAudioDocument(fixture.directory.filePath(QStringLiteral("imported.wav"))), false,
            false);
        QVERIFY2((bool(imported)), "both imports must commit");
    }
    auto *guiClip = *fixture.model().tracks().last()->clips().begin();
    QVERIFY(drainTasks());
    QVERIFY2((fixture.notifications == QList<QList<int>>{{guiClip->id()}}),
             "overlapping GUI and automation checks must only prompt for the GUI clip");
}

void AudioAssetsTests::resolveDecodeTaskProtocol() {
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("media")));
    const auto path = fixture.directory.filePath(QStringLiteral("media/source.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(9600, 0.125f), 2));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto hash = QString::fromLatin1(
        QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha512).toHex());
    file.close();
    auto document =
        missingAudioDocument(fixture.directory.filePath(QStringLiteral("missing/source.wav")));
    auto &draft = document.tracks.first().clips.first();
    draft.audioPathInfo.relativeDir = QStringLiteral("media");
    draft.audioPathInfo.sha512 = hash;

    TaskId resolveId;
    TaskId decodeId;
    std::optional<AudioAssetSnapshotDto> resolving;
    std::optional<AudioAssetSnapshotDto> decoding;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType type, Task *task, qsizetype) {
                if (type != TaskManager::Added)
                    return;
                if (auto *resolve = dynamic_cast<ResolveAudioPathTask *>(task)) {
                    resolveId = resolve->automationTaskId;
                    resolving = resolve->assetSnapshot;
                } else if (auto *decode = dynamic_cast<DecodeAudioTask *>(task)) {
                    decodeId = decode->automationTaskId;
                    decoding = decode->assetSnapshot;
                }
            });
    QVERIFY(fixture.openDocument(document, InvocationSource::PublicMcp));
    const auto before = fixture.runtime().documentVersion();
    const auto clipId = fixture.firstAudioClip()->id();
    QVERIFY(drainTasks());
    QVERIFY(resolving && decoding);
    QCOMPARE(resolving->path, draft.audioPath);
    QCOMPARE(decoding->path, path);
    QCOMPARE(decoding->sourceGeneration, resolving->sourceGeneration + 1);
    const auto *clip = fixture.firstAudioClip();
    QCOMPARE(clip->id(), clipId);
    QCOMPARE(clip->path(), path);
    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(clip->audioInfo().sampleRate, 48000);
    QCOMPARE(clip->audioInfo().channels, 2);
    QCOMPARE(clip->audioInfo().frames, 4800);
    QVERIFY(!clip->audioInfo().peakCache.isEmpty());
    const auto resolved = fixture.runtime().automationTasks().get(before.documentId, resolveId);
    const auto decoded = fixture.runtime().automationTasks().get(before.documentId, decodeId);
    QVERIFY(resolved && decoded);
    QCOMPARE(resolved.get().state, AutomationTaskState::Succeeded);
    QCOMPARE(decoded.get().state, AutomationTaskState::Succeeded);
    QVERIFY(resolved.get().mutation && decoded.get().mutation);
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(fixture.history()->isOnSavePoint());
    QVERIFY(!fixture.history()->canUndo());
    QVERIFY(fixture.notifications.isEmpty() && fixture.messages.isEmpty());
}

void AudioAssetsTests::cascadingRelinkRequiresMatchingAudioIdentity() {
    Fixture fixture;
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("relocated")));
    const auto firstPath = fixture.directory.filePath(QStringLiteral("relocated/first.wav"));
    const auto secondPath = fixture.directory.filePath(QStringLiteral("relocated/second.wav"));
    auto document =
        missingAudioDocument(fixture.directory.filePath(QStringLiteral("gone/first.wav")));
    auto &clips = document.tracks.first().clips;
    clips.append(clips.first());
    clips.last().audioPath = fixture.directory.filePath(QStringLiteral("gone/second.wav"));
    clips.last().properties.start = 480;
    const QStringList paths{firstPath, secondPath};
    QByteArray originalSecondFile;
    for (int index = 0; index < paths.size(); ++index) {
        QVERIFY(TestSupport::writeWave(paths[index], QVector<float>(4800, 0.125f)));
        QFile file(paths[index]);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        if (index == 1)
            originalSecondFile = bytes;
        clips[index].audioPathInfo.sha512 = QString::fromLatin1(
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha512).toHex());
    }
    QVERIFY(TestSupport::writeWave(secondPath, QVector<float>(4800, 0.25f)));
    QVERIFY(fixture.openDocument(document, InvocationSource::PublicMcp));
    QVERIFY(drainTasks());
    const auto audioClips = fixture.model().tracks().first()->clips().toList();
    QCOMPARE(audioClips.size(), 2);
    auto *first = qobject_cast<AudioClip *>(audioClips[0]);
    auto *second = qobject_cast<AudioClip *>(audioClips[1]);
    QVERIFY(first && second);
    QCOMPARE(first->pathStatus(), AudioClip::PathStatus::Missing);
    QCOMPARE(second->pathStatus(), AudioClip::PathStatus::Missing);
    const auto before = fixture.runtime().documentVersion();
    const auto secondAsset = audioAssetSnapshotDto(*second);
    QSignalSpy relocated(fixture.controller, &AudioDecodingController::clipRelocated);
    QList<TaskId> resolving;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType type, Task *task, qsizetype) {
                if (type == TaskManager::Added) {
                    if (auto *resolve = dynamic_cast<ResolveAudioPathTask *>(task))
                        resolving.append(resolve->automationTaskId);
                }
            });
    fixture.controller->resolveMissingClipsNear(firstPath);
    QVERIFY(drainTasks());
    QCOMPARE(first->path(), firstPath);
    QCOMPARE(first->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(first->audioInfo().frames, 4800);
    QCOMPARE(audioAssetSnapshotDto(*second), secondAsset);
    QCOMPARE(second->pathStatus(), AudioClip::PathStatus::Missing);
    QCOMPARE(second->audioInfo().frames, 0);
    QCOMPARE(relocated.size(), 1);
    QCOMPARE(relocated.first().at(0).toInt(), first->id());
    bool mismatchReported = false;
    for (const auto &id : resolving) {
        const auto task = fixture.runtime().automationTasks().get(before.documentId, id);
        QVERIFY(task);
        if (task.get().target == ObjectRef{ObjectKind::Clip, second->id()}) {
            mismatchReported = true;
            QCOMPARE(task.get().state, AutomationTaskState::Failed);
            QVERIFY(task.get().error);
            QCOMPARE(task.get().error->code, AutomationErrorCode::FileNotFound);
        }
    }
    QVERIFY(mismatchReported);
    const auto firstAsset = audioAssetSnapshotDto(*first);
    // Restore exact bytes: regenerating the same PCM can change WAV container metadata.
    QFile restored(secondPath);
    QVERIFY(restored.open(QIODevice::WriteOnly));
    QCOMPARE(restored.write(originalSecondFile), qint64(originalSecondFile.size()));
    restored.close();
    fixture.controller->resolveMissingClipsNear(secondPath);
    QVERIFY(drainTasks());
    QCOMPARE(second->path(), secondPath);
    QCOMPARE(second->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(second->audioInfo().frames, 4800);
    QCOMPARE(second->sourceGeneration(), secondAsset.sourceGeneration + 1);
    QCOMPARE(audioAssetSnapshotDto(*first), firstAsset);
    QCOMPARE(relocated.size(), 2);
    QCOMPARE(relocated.last().at(0).toInt(), second->id());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(fixture.history()->isOnSavePoint());
    QVERIFY(!fixture.history()->canUndo());
}

void AudioAssetsTests::editedImportedAudioRecoversFromItsOriginalDirectory_data() {
    QTest::addColumn<QString>("operation");
    QTest::newRow("clipboard-paste") << QStringLiteral("paste");
    QTest::newRow("undo-manual-relink") << QStringLiteral("relink");
    QTest::newRow("save-relative-source") << QStringLiteral("save-relative");
    QTest::newRow("save-fallback-source") << QStringLiteral("save-fallback");
}

void AudioAssetsTests::editedImportedAudioRecoversFromItsOriginalDirectory() {
    QFETCH(QString, operation);
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    const auto retainInput = qScopeGuard([&] {
        if (QTest::currentTestFailed())
            fixture.directory.setAutoRemove(false);
    });
    const auto referenceDirectory = fixture.directory.filePath(QStringLiteral("source"));
    QVERIFY(QDir().mkpath(QDir(referenceDirectory).filePath(QStringLiteral("media"))));
    const auto sourcePath =
        QDir(referenceDirectory).filePath(QStringLiteral("media/reference.wav"));
    const auto missingPath = operation == QStringLiteral("save-relative")
                                 ? QStringLiteral("media/reference.wav")
                                 : fixture.directory.filePath(QStringLiteral("old/reference.wav"));
    QVERIFY(TestSupport::writeWave(sourcePath, QVector<float>(9600, 0.125f)));
    QByteArray sourceBytes;
    {
        QFile source(sourcePath);
        QVERIFY(source.open(QIODevice::ReadOnly));
        sourceBytes = source.readAll();
    }
    QVERIFY(!sourceBytes.isEmpty());
    const auto digest = QString::fromLatin1(
        QCryptographicHash::hash(sourceBytes, QCryptographicHash::Sha512).toHex());
    QVERIFY(QFile::remove(sourcePath));
    auto document = missingAudioDocument(missingPath);
    auto &draft = document.tracks.first().clips.first();
    draft.audioReferenceDirectory = referenceDirectory;
    draft.audioPathInfo = {QStringLiteral("media"), digest};
    QVERIFY(fixture.openDocument(document, InvocationSource::PublicMcp));
    QVERIFY(drainTasks());
    QPointer<AudioClip> target = fixture.firstAudioClip();
    QVERIFY(target);
    QCOMPARE(target->pathStatus(), AudioClip::PathStatus::Missing);

    if (operation == QStringLiteral("paste")) {
        ClipsInfo copied;
        copied.clips.append(target);
        copied.trackIndexOffsets.append(0);
        auto decoded = ClipsInfo::deserializeFromJson(ClipsInfo::serializeToJson(copied));
        const auto releaseDecoded = qScopeGuard([&] { qDeleteAll(decoded.clips); });
        const auto inserted = fixture.runtime().project().insertClips(
            fixture.command(InvocationSource::Test),
            decoded.preparePaste(fixture.model().tracks(), 960, 0));
        QVERIFY(inserted);
        QVERIFY(!inserted.get().affectedObjects.isEmpty());
        const auto newId = inserted.get().affectedObjects.first().value;
        QVERIFY(newId != target->id());
        target = qobject_cast<AudioClip *>(fixture.model().findClipById(newId));
        QVERIFY(target);
        QVERIFY(drainTasks());
    } else if (operation == QStringLiteral("relink")) {
        const auto replacement = fixture.directory.filePath(QStringLiteral("replacement.wav"));
        QVERIFY(TestSupport::writeWave(replacement, QVector<float>(4800, 0.25f)));
        QVERIFY(fixture.runtime().project().relocateAudioClip(
            fixture.command(InvocationSource::Test), ClipId(target->id()), replacement, {}, {}));
        QVERIFY(drainTasks());
        QCOMPARE(target->audioInfo().frames, 4800);
        QVERIFY(fixture.runtime().history().undo(fixture.command(InvocationSource::Test)));
        QVERIFY(drainTasks());
        QCOMPARE(target->path(), missingPath);
    } else {
        const auto savedDirectory = fixture.directory.filePath(QStringLiteral("saved"));
        QVERIFY(QDir().mkpath(savedDirectory));
        const auto savedPath = QDir(savedDirectory).filePath(QStringLiteral("project.dspx"));
        const auto beforeSave = audioAssetSnapshotDto(*target);
        QVERIFY(fixture.runtime().documents().saveDocumentAs(
            fixture.command(InvocationSource::Test), savedPath));
        QCOMPARE(audioAssetSnapshotDto(*target), beforeSave);
        QCOMPARE(target->referenceDirectory(), referenceDirectory);
        AppModel loaded;
        DspxProjectConverter converter;
        QString error;
        QVERIFY2(converter.load(savedPath, &loaded, error, ImportMode::NewProject),
                 qPrintable(error));
        auto loadedData = loaded.takeProjectData();
        auto reloaded = documentDraftDto(loadedData);
        reloaded.tracks.first().clips.first().audioReferenceDirectory = savedDirectory;
        QVERIFY(fixture.openDocument(reloaded, InvocationSource::Test, savedPath));
        QVERIFY(drainTasks());
        QCOMPARE(fixture.runtime().documentPath(), savedPath);
        target = fixture.firstAudioClip();
        QVERIFY(target);
    }
    QCOMPARE(target->pathStatus(), AudioClip::PathStatus::Missing);
    const auto beforeRecovery = fixture.runtime().documentVersion();
    const auto *undoBeforeRecovery = fixture.history()->nextUndoEntry();
    const auto savedBeforeRecovery = fixture.history()->isOnSavePoint();
    {
        QFile restored(sourcePath);
        QVERIFY(restored.open(QIODevice::WriteOnly));
        QCOMPARE(restored.write(sourceBytes), qint64(sourceBytes.size()));
    }
    fixture.controller->onModelChanged();
    QVERIFY(drainTasks());
    QVERIFY(target);
    QCOMPARE(target->audioInfo().frames, 9600);
    QCOMPARE(QFileInfo(target->path()).canonicalFilePath(),
             QFileInfo(sourcePath).canonicalFilePath());
    QCOMPARE(target->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(fixture.runtime().documentVersion(), beforeRecovery);
    QCOMPARE(fixture.history()->nextUndoEntry(), undoBeforeRecovery);
    QCOMPARE(fixture.history()->isOnSavePoint(), savedBeforeRecovery);
}

void AudioAssetsTests::resolutionRetryPreservesSource() {
    Fixture fixture;
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("moved")));
    const auto audioPath = fixture.directory.filePath(QStringLiteral("moved/missing.wav"));
    const auto projectPath = fixture.directory.filePath(QStringLiteral("moved/project.dspx"));
    QVERIFY(TestSupport::writeWave(audioPath, QVector<float>(4800, 0.1f)));
    const auto opened = fixture.open(InvocationSource::PublicMcp);
    QVERIFY2((bool(opened)), "the retry fixture must open");
    const auto documentId = fixture.runtime().documentVersion().documentId;
    const auto clipId = fixture.firstAudioClip()->id();
    QObject observations;
    bool moved = false;
    QObject::connect(taskManager, &TaskManager::taskChanged, &observations,
                     [&](TaskManager::TaskChangeType type, Task *task, qsizetype) {
                         if (type != TaskManager::Added || moved ||
                             !dynamic_cast<ResolveAudioPathTask *>(task))
                             return;
                         moved = true;
                         const auto saved = fixture.runtime().documents().saveDocument(
                             fixture.command(InvocationSource::TrustedGui), projectPath, false);
                         QVERIFY2(saved, qPrintable(saved ? QString{} : saved.getError().message));
                     });
    QVERIFY(drainTasks());
    QVERIFY(moved);
    QVERIFY(QFileInfo(projectPath).isFile());
    QCOMPARE(fixture.runtime().documentPath(), projectPath);
    QCOMPARE(fixture.runtime().documentVersion().documentId, documentId);
    auto *clip = fixture.firstAudioClip();
    QCOMPARE(clip->id(), clipId);
    QCOMPARE(clip->path(), audioPath);
    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Unconfirmed);
    QCOMPARE(clip->audioInfo().frames, 4800);
    QVERIFY(!clip->audioInfo().peakCache.isEmpty());
    QVERIFY(fixture.notifications.isEmpty());
    QVERIFY(fixture.messages.isEmpty());
    QVERIFY(!fixture.history()->canUndo());

    AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    AutomationFileGuard fileGuard;
    AdmissionController admission;
    PublicAutomationRegistry registry(fixture.runtime(), access, fileGuard, admission);
    const auto beforeReadback = fixture.runtime().documentVersion();
    const auto beforeAsset = audioAssetSnapshotDto(*clip);
    const QJsonObject arguments{
        {QStringLiteral("document_id"), documentId.toString()},
        {QStringLiteral("clip_id"),     clipId               }
    };
    for (const bool authorized : {false, true, false}) {
        if (authorized)
            QVERIFY(fileGuard.addSessionGrant(audioPath, FileAccessPurpose::Read));
        else
            fileGuard.clearSessionGrants();
        const auto accessBefore = fileGuard.snapshot();
        const auto result = registry.invoke(QStringLiteral("audio_clips.get"), arguments);
        QVERIFY2(result, qPrintable(result ? QString{} : result.getError().message));
        const auto snapshot = result.get().value(QStringLiteral("snapshot")).toObject();
        const auto expectedPath = authorized ? QFileInfo(audioPath).canonicalFilePath() : QString();
        QCOMPARE(snapshot.value(QStringLiteral("path")).toString(), expectedPath);
        QCOMPARE(snapshot.value(QStringLiteral("path_status")).toString(),
                 QStringLiteral("candidate"));
        QCOMPARE(snapshot.value(QStringLiteral("candidate_paths")).toArray(),
                 authorized ? QJsonArray{expectedPath} : QJsonArray{});
        QCOMPARE(fileGuard.snapshot(), accessBefore);
        QCOMPARE(audioAssetSnapshotDto(*clip), beforeAsset);
        QCOMPARE(fixture.runtime().documentVersion(), beforeReadback);
        QVERIFY(!fixture.history()->canUndo());
    }
}

void AudioAssetsTests::audioPreparationWaitsForTheSaveDecision_data() {
    QTest::addColumn<bool>("replaceDocument");
    QTest::addColumn<bool>("resolvePath");
    QTest::addColumn<bool>("cascadeRelink");
    QTest::newRow("cancel-new-applies-waveform-to-original-document") << false << false << false;
    QTest::newRow("discard-original-drops-completed-waveform") << true << false << false;
    QTest::newRow("cancel-new-applies-resolved-path-to-original-document")
        << false << true << false;
    QTest::newRow("discard-original-drops-resolved-path") << true << true << false;
    QTest::newRow("cancel-new-applies-cascade-relink-to-original-document")
        << false << true << true;
    QTest::newRow("discard-original-drops-cascade-relink") << true << true << true;
}

void AudioAssetsTests::audioPreparationWaitsForTheSaveDecision() {
    QFETCH(bool, replaceDocument);
    QFETCH(bool, resolvePath);
    QFETCH(bool, cascadeRelink);
    Fixture fixture;
    auto *workflow = DocumentWorkflowController::instance();
    QVERIFY(fixture.directory.isValid());
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("relocated")));
    const auto path = fixture.directory.filePath(
        cascadeRelink ? QStringLiteral("relocated/pending.wav") : QStringLiteral("pending.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    const auto initialPath =
        resolvePath ? fixture.directory.filePath(QStringLiteral("missing/pending.wav")) : path;
    auto document = missingAudioDocument(initialPath);
    if (resolvePath) {
        QFile source(path);
        QVERIFY(source.open(QIODevice::ReadOnly));
        document.tracks.first().clips.first().audioPathInfo.sha512 = QString::fromLatin1(
            QCryptographicHash::hash(source.readAll(), QCryptographicHash::Sha512).toHex());
    }
    if (cascadeRelink) {
        QVERIFY(fixture.openDocument(document, InvocationSource::InternalAutomation));
        QVERIFY(drainTasks());
        QCOMPARE(fixture.firstAudioClip()->pathStatus(), AudioClip::PathStatus::Missing);
    }
    QTRY_COMPARE(QThreadPool::globalInstance()->activeThreadCount(), 0);
    TestSupport::ThreadPoolBarrier worker;
    QTRY_VERIFY_WITH_TIMEOUT(worker.ready(), 5000);
    QPointer<Task> preparedTask;
    bool completionDelivered = false;
    TaskId taskId;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                if (change != TaskManager::Added || !taskId.isNull())
                    return;
                if (resolvePath) {
                    const auto *candidate = dynamic_cast<ResolveAudioPathTask *>(task);
                    if (!candidate)
                        return;
                    taskId = candidate->automationTaskId;
                } else {
                    const auto *candidate = dynamic_cast<DecodeAudioTask *>(task);
                    if (!candidate)
                        return;
                    taskId = candidate->automationTaskId;
                }
                preparedTask = task;
                connect(
                    task, &Task::finished, &observations, [&] { completionDelivered = true; },
                    Qt::QueuedConnection);
            });
    if (cascadeRelink)
        fixture.controller->resolveMissingClipsNear(path);
    else
        QVERIFY(fixture.openDocument(document, InvocationSource::InternalAutomation));
    QTRY_VERIFY_WITH_TIMEOUT(preparedTask, 5000);
    const QPointer<AudioClip> audio(fixture.firstAudioClip());
    QVERIFY(audio);
    QVERIFY(audio->audioInfo().peakCache.isEmpty());
    QVERIFY(fixture.runtime().project().renameTrack(fixture.command(InvocationSource::TrustedGui),
                                                    TrackId(fixture.model().tracks().first()->id()),
                                                    QStringLiteral("Unsaved edit")));
    const auto before = fixture.runtime().documentVersion();
    const auto *historyBefore = fixture.history()->nextUndoEntry();
    SaveDecisionUi ui;
    workflow->setUi(&ui);
    fixture.controller->setGuiServices(workflow);
    const auto restoreUi = qScopeGuard([&] { workflow->setUi(nullptr); });
    bool prompted = false;
    ui.decide = [&] {
        prompted = true;
        expect(workflow->busy(), "the save decision must keep the document workflow busy");
        worker.resume();
        const auto completed = QTest::qWaitFor([&] { return completionDelivered; }, 5000);
        expect(completed, "the audio worker must finish during the save decision");
        expect(preparedTask && taskManager->tasks().contains(preparedTask),
               "the completed task must remain owned until writeback resumes");
        expect(audio && audio->audioInfo().peakCache.isEmpty(),
               "the waveform must not be written while the workflow is busy");
        expect(audio && audio->path() == initialPath,
               "the source path must not change during the save decision");
        expect(fixture.runtime().documentVersion() == before &&
                   fixture.history()->nextUndoEntry() == historyBefore,
               "deferred completion must preserve the document and user history");
        return replaceDocument ? SaveDecision::Discard : SaveDecision::Cancel;
    };
    workflow->requestNew();
    QTRY_VERIFY_WITH_TIMEOUT(prompted && !workflow->busy(), 10000);
    QVERIFY(ui.errors.isEmpty());
    QVERIFY(drainTasks());
    QVERIFY(!preparedTask);
    if (replaceDocument) {
        QVERIFY(fixture.runtime().documentVersion().documentId != before.documentId);
        QVERIFY(!audio);
        QVERIFY(fixture.history()->isOnSavePoint());
        QVERIFY(!fixture.history()->canUndo());
    } else {
        QVERIFY(audio);
        QCOMPARE(fixture.runtime().documentVersion(), before);
        QCOMPARE(fixture.history()->nextUndoEntry(), historyBefore);
        QTRY_COMPARE(audio->audioInfo().frames, 4800);
        QTRY_VERIFY(!audio->audioInfo().peakCache.isEmpty());
        QCOMPARE(audio->path(), path);
        QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
        const auto completed = fixture.runtime().tasks().getTask(before.documentId, taskId);
        QVERIFY(completed);
        QCOMPARE(completed.get().state, AutomationTaskState::Succeeded);
    }
}

void AudioAssetsTests::removingTrackCancelsPendingResolution() {
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    const auto path = fixture.directory.filePath(QStringLiteral("pending.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    auto document =
        missingAudioDocument(fixture.directory.filePath(QStringLiteral("missing/pending.wav")));
    QFile source(path);
    QVERIFY(source.open(QIODevice::ReadOnly));
    document.tracks.first().clips.first().audioPathInfo.sha512 = QString::fromLatin1(
        QCryptographicHash::hash(source.readAll(), QCryptographicHash::Sha512).toHex());
    source.close();
    QTRY_COMPARE(QThreadPool::globalInstance()->activeThreadCount(), 0);
    TestSupport::ThreadPoolBarrier worker;
    QTRY_VERIFY_WITH_TIMEOUT(worker.ready(), 5000);
    TaskId taskId;
    QPointer<ResolveAudioPathTask> resolving;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *candidate = dynamic_cast<ResolveAudioPathTask *>(task);
                if (change == TaskManager::Added && candidate && taskId.isNull()) {
                    resolving = candidate;
                    taskId = candidate->automationTaskId;
                }
            });
    QVERIFY(fixture.openDocument(document, InvocationSource::InternalAutomation));
    QTRY_VERIFY(resolving);
    const auto base = fixture.runtime().documentVersion();
    const ClipId clipId(fixture.firstAudioClip()->id());
    const TrackId trackId(fixture.model().tracks().first()->id());
    QVERIFY(fixture.runtime().project().removeTracks(fixture.command(InvocationSource::TrustedGui),
                                                     {trackId}));
    const auto afterRemoval = fixture.runtime().documentVersion();
    const auto afterModel = TestSupport::projectSnapshot(fixture.model());
    const auto *afterUndo = fixture.history()->nextUndoEntry();
    QCOMPARE(afterRemoval.revision, base.revision + 1);
    worker.resume();
    QVERIFY(drainTasks());
    QVERIFY(!resolving);
    const auto canceled = fixture.runtime().tasks().getTask(base.documentId, taskId);
    QVERIFY(canceled);
    QCOMPARE(canceled.get().state, AutomationTaskState::Canceled);
    QCOMPARE(fixture.runtime().documentVersion(), afterRemoval);
    QCOMPARE(TestSupport::projectSnapshot(fixture.model()), afterModel);
    QCOMPARE(fixture.history()->nextUndoEntry(), afterUndo);
    QVERIFY(fixture.runtime().history().undo(fixture.command(InvocationSource::TrustedGui)));
    QVERIFY(drainTasks());
    const auto *restored = fixture.firstAudioClip();
    QVERIFY(restored && restored->id() == clipId.value());
    QCOMPARE(restored->path(), path);
    QCOMPARE(restored->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(restored->audioInfo().frames, 4800);
    QVERIFY(!restored->audioInfo().peakCache.isEmpty());
    QVERIFY(!fixture.history()->canUndo());
}

void AudioAssetsTests::unlinkingAudioSourcePreservesOpenDecodeUntilReload() {
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    const auto path = fixture.directory.filePath(QStringLiteral("removed-before-read.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    TaskId taskId;
    QPointer<DecodeAudioTask> decoding;
    bool removed = false;
    QString removalError;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *candidate = dynamic_cast<DecodeAudioTask *>(task);
                if (change != TaskManager::Added || !candidate || !taskId.isNull())
                    return;
                taskId = candidate->automationTaskId;
                decoding = candidate;
                QFile source(path);
                removed = source.remove();
                removalError = source.errorString();
            });
    QVERIFY(fixture.openDocument(missingAudioDocument(path), InvocationSource::InternalAutomation));
    const auto before = fixture.runtime().documentVersion();
    QVERIFY(drainTasks());
    QVERIFY(!taskId.isNull());
#ifdef Q_OS_WIN
    if (!removed)
        QSKIP("The Windows audio source holds the file without delete sharing");
#endif
    QVERIFY2(removed, qPrintable(removalError));
    QVERIFY(!decoding);
    auto *audio = fixture.firstAudioClip();
    QVERIFY(audio);
    QCOMPARE(audio->path(), path);
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(audio->audioInfo().frames, 4800);
    QVERIFY(!audio->audioInfo().peakCache.isEmpty());
    const auto completed = fixture.runtime().tasks().getTask(before.documentId, taskId);
    QVERIFY(completed);
    QCOMPARE(completed.get().state, AutomationTaskState::Succeeded);
    QVERIFY(fixture.openDocument(missingAudioDocument(path), InvocationSource::InternalAutomation));
    QVERIFY(drainTasks());
    QVERIFY(fixture.runtime().documentVersion().documentId != before.documentId);
    QVERIFY(fixture.firstAudioClip());
    QCOMPARE(fixture.firstAudioClip()->pathStatus(), AudioClip::PathStatus::Missing);
    QVERIFY(fixture.firstAudioClip()->audioInfo().peakCache.isEmpty());
    QVERIFY(fixture.history()->isOnSavePoint());
    QVERIFY(!fixture.history()->canUndo());
}

void AudioAssetsTests::decodeBackendFailurePreservesTheDocumentAndAllowsReopen_data() {
    QTest::addColumn<bool>("removeSource");
    QTest::addColumn<QString>("backendFailure");
    QTest::newRow("decoder-unavailable") << false << QStringLiteral("open");
    QTest::newRow("file-disappeared-before-decode") << true << QStringLiteral("open");
    QTest::newRow("decoder-read-error") << false << QStringLiteral("read-error");
    QTest::newRow("decoder-incomplete-data") << false << QStringLiteral("early-end");
}

void AudioAssetsTests::decodeBackendFailurePreservesTheDocumentAndAllowsReopen() {
    QFETCH(bool, removeSource);
    QFETCH(QString, backendFailure);
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    const auto path = fixture.directory.filePath(QStringLiteral("unavailable-backend.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    TaskId taskId;
    QPointer<DecodeAudioTask> decoding;
    bool removed = false;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *candidate = dynamic_cast<DecodeAudioTask *>(task);
                if (change != TaskManager::Added || !candidate || !taskId.isNull())
                    return;
                taskId = candidate->automationTaskId;
                decoding = candidate;
                delete candidate->io;
                candidate->io = backendFailure == QStringLiteral("open")
                                    ? static_cast<talcs::AbstractAudioFormatIO *>(
                                          new TestSupport::UnavailableAudioBackend)
                                    : new TestSupport::IncompleteAudioBackend(
                                          backendFailure == QStringLiteral("read-error") ? -1 : 0);
                if (removeSource)
                    removed = QFile::remove(path);
            });
    QVERIFY(fixture.openDocument(missingAudioDocument(path), InvocationSource::InternalAutomation));
    const auto before = fixture.runtime().documentVersion();
    QVERIFY(drainTasks());
    QVERIFY(!taskId.isNull() && !decoding);
#ifdef Q_OS_WIN
    if (removeSource && !removed)
        QSKIP("The Windows audio source holds the file without delete sharing");
#endif
    QVERIFY(!removeSource || removed);
    const auto failed = fixture.runtime().tasks().getTask(before.documentId, taskId);
    QVERIFY(failed);
    QCOMPARE(failed.get().state, AutomationTaskState::Failed);
    QVERIFY(failed.get().error);
    QCOMPARE(failed.get().error->code,
             removeSource ? AutomationErrorCode::FileNotFound : AutomationErrorCode::IoError);
    auto *clip = fixture.firstAudioClip();
    QVERIFY(clip);
    QCOMPARE(clip->path(), path);
    QCOMPARE(clip->pathStatus(),
             removeSource ? AudioClip::PathStatus::Missing : AudioClip::PathStatus::Normal);
    QVERIFY(clip->audioInfo().peakCache.isEmpty());
    QCOMPARE(fixture.runtime().documentVersion(), before);
    QVERIFY(fixture.history()->isOnSavePoint());
    QVERIFY(!fixture.history()->canUndo());

    if (removeSource)
        QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    QVERIFY(fixture.openDocument(missingAudioDocument(path), InvocationSource::InternalAutomation));
    QVERIFY(drainTasks());
    QVERIFY(fixture.runtime().documentVersion().documentId != before.documentId);
    clip = fixture.firstAudioClip();
    QVERIFY(clip);
    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(clip->audioInfo().frames, 4800);
    QVERIFY(!clip->audioInfo().peakCache.isEmpty());
    QVERIFY(fixture.history()->isOnSavePoint());
    QVERIFY(!fixture.history()->canUndo());
}

void AudioAssetsTests::removingAudioTargetsCancelsPendingDecode_data() {
    QTest::addColumn<bool>("removeTrack");
    QTest::newRow("remove-clip") << false;
    QTest::newRow("remove-track") << true;
}

void AudioAssetsTests::removingAudioTargetsCancelsPendingDecode() {
    QFETCH(bool, removeTrack);
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    const auto path = fixture.directory.filePath(QStringLiteral("pending.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(4800, 0.25f)));
    QSemaphore entered;
    QSemaphore release;
    std::atomic_bool paused = false;
    TaskId taskId;
    QPointer<DecodeAudioTask> decoding;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *candidate = dynamic_cast<DecodeAudioTask *>(task);
                if (change != TaskManager::Added || !candidate || !taskId.isNull())
                    return;
                taskId = candidate->automationTaskId;
                decoding = candidate;
                connect(
                    candidate, &Task::statusUpdated, &observations,
                    [&](const TaskStatus &) {
                        if (!paused.exchange(true)) {
                            entered.release();
                            release.acquire();
                        }
                    },
                    Qt::DirectConnection);
            });
    const auto finishWorker = qScopeGuard([&] {
        if (decoding)
            decoding->terminate();
        release.release();
        const bool finished = QTest::qWaitFor([&] { return !decoding; }, 10000);
        QTest::qVerify(finished, "decode finished", "release the paused decoder", __FILE__,
                       __LINE__);
    });
    QVERIFY(fixture.openDocument(missingAudioDocument(path), InvocationSource::InternalAutomation));
    QTRY_COMPARE(entered.available(), 1);
    QVERIFY(decoding);
    const auto base = fixture.runtime().documentVersion();
    const ClipId clipId(fixture.firstAudioClip()->id());
    const TrackId trackId(fixture.model().tracks().first()->id());
    auto command = fixture.command(InvocationSource::TrustedGui);
    if (removeTrack)
        QVERIFY(fixture.runtime().project().removeTracks(command, {trackId}));
    else
        QVERIFY(fixture.runtime().project().removeClips(command, {clipId}));
    const auto afterRemoval = fixture.runtime().documentVersion();
    const auto afterModel = TestSupport::projectSnapshot(fixture.model());
    const auto *afterUndo = fixture.history()->nextUndoEntry();
    QCOMPARE(afterRemoval.revision, base.revision + 1);
    release.release();
    QVERIFY(drainTasks());
    QTRY_VERIFY(!decoding);
    const auto canceled = fixture.runtime().tasks().getTask(base.documentId, taskId);
    QVERIFY(canceled);
    QCOMPARE(canceled.get().state, AutomationTaskState::Canceled);
    QCOMPARE(fixture.runtime().documentVersion(), afterRemoval);
    QCOMPARE(TestSupport::projectSnapshot(fixture.model()), afterModel);
    QCOMPARE(fixture.history()->nextUndoEntry(), afterUndo);
    QVERIFY(fixture.runtime().history().undo(fixture.command(InvocationSource::TrustedGui)));
    QVERIFY(drainTasks());
    auto *restored = fixture.firstAudioClip();
    QVERIFY(restored && restored->id() == clipId.value());
    QCOMPARE(restored->pathStatus(), AudioClip::PathStatus::Normal);
    QVERIFY(!restored->audioInfo().peakCache.isEmpty());
    QVERIFY(!fixture.history()->canUndo());
}

void AudioAssetsTests::relocatedDecodeNotification() {
    enum class ResolutionCase { Candidate, Verified, Cascade };

    for (const auto source : {InvocationSource::TrustedGui, InvocationSource::PublicMcp}) {
        for (const auto resolution :
             {ResolutionCase::Candidate, ResolutionCase::Verified, ResolutionCase::Cascade}) {
            Fixture fixture;
            const QByteArray bytes("invalid audio content");
            const auto relocated = fixture.directory.filePath(QStringLiteral("invalid.wav"));
            const auto writeCandidate = [&] {
                QFile file(relocated);
                return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
            };
            if (resolution != ResolutionCase::Cascade && !writeCandidate())
                QVERIFY2((false), "the undecodable candidate must be created");
            auto document = missingAudioDocument(
                fixture.directory.filePath(QStringLiteral("gone/invalid.wav")));
            if (resolution != ResolutionCase::Candidate) {
                document.tracks.first().clips.first().audioPathInfo.sha512 = QString::fromLatin1(
                    QCryptographicHash::hash(bytes, QCryptographicHash::Sha512).toHex());
            }
            const auto opened = fixture.openDocument(document, source);
            QVERIFY2((bool(opened)), "the relocation fixture must open");
            QVERIFY(drainTasks());
            if (resolution == ResolutionCase::Cascade) {
                if (!writeCandidate())
                    QVERIFY2((false), "the cascade candidate must be created");
                const auto cascade = fixture.runtime().dispatcher().dispatchApplicationCommand<int>(
                    QStringLiteral("test.cascade"), {.source = source},
                    [&](bool) -> AutomationResult<int> {
                        fixture.controller->resolveMissingClipsNear(relocated);
                        return 0;
                    });
                QVERIFY2((bool(cascade)), "cascade resolution must start");
                QVERIFY(drainTasks());
            }
            QVERIFY2((fixture.firstAudioClip()->path() == relocated),
                     "the candidate must be adopted before decoding");
            const bool reported =
                std::any_of(fixture.messages.cbegin(), fixture.messages.cend(),
                            [&](const QString &message) { return message.contains(relocated); });
            QVERIFY2((reported == (source == InvocationSource::TrustedGui)),
                     "decode failures after resolver writeback must retain GUI origin");
        }
    }
}

namespace {
    // Load-state edges reported for one clip, in emission order
    QList<AppGlobal::AudioClipLoadState> loadStateEdges(const QSignalSpy &spy, const int clipId) {
        QList<AppGlobal::AudioClipLoadState> edges;
        for (const auto &arguments : spy) {
            if (arguments.at(0).toInt() == clipId)
                edges.append(arguments.at(1).value<AppGlobal::AudioClipLoadState>());
        }
        return edges;
    }
}

void AudioAssetsTests::loadStateCoversPathResolution() {
    Fixture fixture;
    QSignalSpy states(fixture.controller, &AudioDecodingController::loadStateChanged);
    QVERIFY(fixture.open(InvocationSource::PublicMcp));
    const auto clipId = fixture.firstAudioClip()->id();
    QVERIFY(drainTasks());

    const auto *clip = fixture.firstAudioClip();
    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Missing);
    QCOMPARE(fixture.controller->loadState(clip), AppGlobal::AudioClipLoadState::Missing);
    // While the resolver searches for the file the clip is loading, and it must never report
    // loaded in between: the empty clip body would read as silence.
    const auto edges = loadStateEdges(states, clipId);
    QCOMPARE(edges.size(), 2);
    QCOMPARE(edges.at(0), AppGlobal::AudioClipLoadState::Loading);
    QCOMPARE(edges.at(1), AppGlobal::AudioClipLoadState::Missing);
}

void AudioAssetsTests::loadStateStaysLoadingAcrossTheResolveHandoff() {
    Fixture fixture;
    QVERIFY(fixture.directory.isValid());
    QVERIFY(QDir(fixture.directory.path()).mkdir(QStringLiteral("media")));
    const auto path = fixture.directory.filePath(QStringLiteral("media/source.wav"));
    QVERIFY(TestSupport::writeWave(path, QVector<float>(9600, 0.125f), 2));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto hash = QString::fromLatin1(
        QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha512).toHex());
    file.close();
    auto document =
        missingAudioDocument(fixture.directory.filePath(QStringLiteral("missing/source.wav")));
    auto &draft = document.tracks.first().clips.first();
    draft.audioPathInfo.relativeDir = QStringLiteral("media");
    draft.audioPathInfo.sha512 = hash;

    QSignalSpy states(fixture.controller, &AudioDecodingController::loadStateChanged);
    QVERIFY(fixture.openDocument(document, InvocationSource::PublicMcp));
    const auto clipId = fixture.firstAudioClip()->id();
    QVERIFY(drainTasks());

    const auto *clip = fixture.firstAudioClip();
    QCOMPARE(clip->path(), path);
    QCOMPARE(fixture.controller->loadState(clip), AppGlobal::AudioClipLoadState::Loaded);
    // A resolution hit hands off to a decode inside one commit. The clip stays loading across that
    // handoff instead of dipping back to loaded and immediately returning to loading.
    const auto edges = loadStateEdges(states, clipId);
    QCOMPARE(edges.size(), 2);
    QCOMPARE(edges.at(0), AppGlobal::AudioClipLoadState::Loading);
    QCOMPARE(edges.at(1), AppGlobal::AudioClipLoadState::Loaded);
}

void AudioAssetsTests::missingClipKeepsItsHintDuringCascadeRetry() {
    Fixture fixture;
    auto document =
        missingAudioDocument(fixture.directory.filePath(QStringLiteral("gone/missing.wav")));
    document.tracks.first().clips.first().audioPathInfo.sha512 =
        QStringLiteral("6b4f9c0d5e8a1726354b0d9e8f7a6c5b4d3e2f1a0b9c8d7e6f5a4b3c2d1e0f9a");
    QVERIFY(fixture.openDocument(document, InvocationSource::PublicMcp));
    QVERIFY(drainTasks());

    const auto *clip = fixture.firstAudioClip();
    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Missing);
    QSignalSpy states(fixture.controller, &AudioDecodingController::loadStateChanged);
    fixture.controller->resolveMissingClipsNear(
        fixture.directory.filePath(QStringLiteral("elsewhere/missing.wav")));
    QVERIFY(drainTasks());

    QCOMPARE(clip->pathStatus(), AudioClip::PathStatus::Missing);
    // A retry over an already-missing clip must not flash the loading placeholder back in
    QCOMPARE(loadStateEdges(states, clip->id()).size(), 0);
}
