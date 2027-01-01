#include "tst_document_io.h"

#include "Automation/AutomationDispatcher.h"
#include "Automation/CoreRuntime.h"
#include "Automation/OperationIds.h"
#include "Automation/ProjectAutomationDtos.h"
#include "TestRuntime.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>

#include <QCoreApplication>
#include <QtTest>
#include <QDataStream>
#include <QFile>
#include <QIODevice>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QTextStream>

#include <algorithm>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

namespace {


    struct DocumentHostState {
        LoopSettings loopSettings;
        bool saveSucceeds = true;
        int saveCalls = 0;
        QString lastSavePath;
        std::function<void()> duringSerialize;
        QString claimedPath;
        QByteArray lastSavedModel;
        QList<Automation::DocumentId> replacementNotifications;
        QList<Automation::DocumentCommitInfo> commits;
        QStringList trace;
        int stateResetCalls = 0;
        std::function<void(const Automation::DocumentCommitInfo &)> onCommit;
    };

    Automation::DocumentRuntimeServices documentServices(DocumentHostState &host) {
        Automation::DocumentRuntimeServices services;
        services.applyLoopSettings = [&host](const LoopSettings &settings) {
            host.loopSettings = settings;
            host.trace.append(QStringLiteral("loop"));
        };
        services.serializeProject = [&host](const QString &path, const AppModel *model,
                                            QByteArray &content, QString &errorMessage) {
            ++host.saveCalls;
            host.lastSavePath = path;
            if (!host.saveSucceeds) {
                errorMessage = QStringLiteral("controlled save failure");
                return false;
            }
            host.lastSavedModel =
                QJsonDocument(TestSupport::projectSnapshot(*model)).toJson(QJsonDocument::Compact);
            content = QByteArrayLiteral("project");
            if (host.duringSerialize)
                host.duringSerialize();
            return true;
        };
        services.pathOwnedByAnotherDocument = [&host](const QString &path) {
            return !host.claimedPath.isEmpty() && host.claimedPath == path;
        };
        services.beforeReplaceGeneration = [&host](const Automation::DocumentId &documentId) {
            host.replacementNotifications.append(documentId);
            host.trace.append(QStringLiteral("generation"));
        };
        services.resetDocumentScopedState = [&host] {
            ++host.stateResetCalls;
            host.trace.append(QStringLiteral("reset"));
        };
        services.afterCommit = [&host](const Automation::DocumentCommitInfo &info) {
            host.commits.append(info);
            host.trace.append(QStringLiteral("commit"));
            if (host.onCommit)
                host.onCommit(info);
        };
        return services;
    }

    class LifecycleFixture final {
    public:
        LifecycleFixture()
            : history(resetHistory()), runtime(&model, history, documentServices(host)) {
            QObject::connect(&model, &AppModel::modelChanged, &model,
                             [this] { host.trace.append(QStringLiteral("model")); });
        }

        ~LifecycleFixture() {
            history->reset();
        }

        AppModel model;
        HistoryManager *history;
        DocumentHostState host;
        Automation::CoreRuntime runtime;

    private:
        static HistoryManager *resetHistory() {
            auto *history = HistoryManager::instance();
            history->reset(HistoryManager::ResetState::Saved);
            return history;
        }
    };

    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime,
                                              QString idempotencyKey = {},
                                              const bool validateOnly = false) {
        return {
            .expected = runtime.documentVersion(),
            .validateOnly = validateOnly,
            .idempotencyKey = std::move(idempotencyKey),
            .source = Automation::InvocationSource::Test,
        };
    }

    Automation::DocumentDraftDto makeDocumentDraft(const QString &trackName,
                                                   const QString &clientRef,
                                                   const LoopSettings &loopSettings = {}) {
        AppModel source;
        source.newProject();
        auto draft = Automation::documentDraftDto(source.takeProjectData(), loopSettings);
        if (!draft.tracks.isEmpty()) {
            auto &track = draft.tracks.first();
            track.name = trackName;
            track.clientRef = clientRef + QStringLiteral("-track");
            if (!track.clips.isEmpty()) {
                track.clips.first().properties.name = trackName + QStringLiteral(" Clip");
                track.clips.first().clientRef = clientRef + QStringLiteral("-clip");
            }
        }
        return draft;
    }

    QByteArray projectDigest(const Automation::ProjectSnapshotDto &project) {
        QByteArray result;
        QDataStream stream(&result, QIODevice::WriteOnly);
        stream << project.document.documentId.toString() << project.document.revision
               << project.tracks.size();
        for (const auto &track : project.tracks) {
            auto completeTrack = track.data;
            stream << track.id.value() << track.clips.size();
            for (const auto &clip : track.clips) {
                completeTrack.clips.append(clip.data);
                stream << clip.id.value() << clip.trackId.value();
            }
            stream << Automation::fingerprint(completeTrack);
        }
        return result;
    }

    QByteArray timelineDigest(const Automation::TimelineSnapshotDto &timeline) {
        QByteArray result;
        QDataStream stream(&result, QIODevice::WriteOnly);
        stream << timeline.document.documentId.toString() << timeline.document.revision
               << timeline.tempos.size();
        for (const auto &tempo : timeline.tempos)
            stream << tempo.pos << tempo.value;
        stream << timeline.timeSignatures.size();
        for (const auto &signature : timeline.timeSignatures)
            stream << signature.barIndex << signature.numerator << signature.denominator;
        return result;
    }

    struct StateDigest {
        Automation::DocumentSnapshotDto document;
        Automation::HistoryStateDto history;
        QByteArray project;
        QByteArray timeline;
        QByteArray serializedModel;
        QList<Automation::AutomationTaskSnapshot> tasks;
        QList<quintptr> objectAddresses;
        LoopSettings loopSettings;
        qsizetype idempotencyRecords = 0;
        int replacementNotifications = 0;
        qsizetype commitNotifications = 0;
    };

    std::optional<StateDigest> captureState(LifecycleFixture &fixture) {
        const auto version = fixture.runtime.documentVersion();
        const auto document = fixture.runtime.documents().getDocument(version.documentId);
        const auto history = fixture.runtime.history().getState(version.documentId);
        const auto project = fixture.runtime.project().getProject(version.documentId);
        const auto timeline = fixture.runtime.timeline().getTimeline(version.documentId);
        const auto idempotencyRecords =
            fixture.runtime.dispatcher().dispatchDocumentQuery<qsizetype>(
                Automation::OperationIds::documents::get, version.documentId,
                [](Automation::DocumentSession &session) {
                    return Automation::AutomationResult<qsizetype>(
                        session.idempotencyStore().size());
                });
        if (!document || !history || !project || !timeline || !idempotencyRecords)
            return std::nullopt;

        StateDigest result;
        result.document = document.get();
        result.history = history.get();
        result.project = projectDigest(project.get());
        result.timeline = timelineDigest(timeline.get());
        result.serializedModel = QJsonDocument(TestSupport::projectSnapshot(fixture.model))
                                     .toJson(QJsonDocument::Compact);
        result.tasks = fixture.runtime.automationTasks().list(version.documentId);
        std::sort(result.tasks.begin(), result.tasks.end(),
                  [](const auto &left, const auto &right) {
                      return left.taskId.toString() < right.taskId.toString();
                  });
        for (const auto *track : fixture.model.tracks()) {
            result.objectAddresses.append(reinterpret_cast<quintptr>(track));
            for (const auto *clip : track->clips())
                result.objectAddresses.append(reinterpret_cast<quintptr>(clip));
        }
        result.loopSettings = fixture.host.loopSettings;
        result.idempotencyRecords = idempotencyRecords.get();
        result.replacementNotifications = fixture.host.replacementNotifications.size();
        result.commitNotifications = fixture.host.commits.size();
        return result;
    }

    bool sameDocument(const Automation::DocumentSnapshotDto &left,
                      const Automation::DocumentSnapshotDto &right) {
        return left.document == right.document && left.path == right.path &&
               left.projectName == right.projectName && left.lifecycle == right.lifecycle &&
               left.busy == right.busy && left.saved == right.saved;
    }

    bool sameHistory(const Automation::HistoryStateDto &left,
                     const Automation::HistoryStateDto &right) {
        return left.document == right.document && left.canUndo == right.canUndo &&
               left.canRedo == right.canRedo && left.onSavePoint == right.onSavePoint &&
               left.undoName == right.undoName && left.redoName == right.redoName;
    }

    bool sameState(const StateDigest &left, const StateDigest &right) {
        return sameDocument(left.document, right.document) &&
               sameHistory(left.history, right.history) && left.project == right.project &&
               left.timeline == right.timeline && left.serializedModel == right.serializedModel &&
               left.tasks == right.tasks && left.objectAddresses == right.objectAddresses &&
               left.loopSettings == right.loopSettings &&
               left.idempotencyRecords == right.idempotencyRecords &&
               left.replacementNotifications == right.replacementNotifications &&
               left.commitNotifications == right.commitNotifications;
    }

    enum class PreparationOutcome {
        Ready,
        Failed,
        Canceled,
    };

    class ControlledPreparationGate final {
    public:
        bool deliver(const PreparationOutcome outcome, const std::function<void()> &commit) {
            ++completionCount;
            if (outcome != PreparationOutcome::Ready)
                return false;
            ++commitCount;
            commit();
            return true;
        }

        int completionCount = 0;
        int commitCount = 0;
    };

    struct GenerationObjectIndex {
        Automation::DocumentId oldDocument;
        Automation::DocumentId currentDocument;
        int collidingObjectId = -1;

        [[nodiscard]] bool contains(const Automation::DocumentId &documentId,
                                    const int objectId) const {
            return objectId == collidingObjectId &&
                   (documentId == oldDocument || documentId == currentDocument);
        }
    };


}

void DocumentIOTests::initialUntitledSession() {
    constexpr auto scenario = "AFC-DOC-LIFECYCLE-001";
    AutomationTestSupport::TestRuntime fixture;
    auto &runtime = fixture.runtime();
    const auto version = runtime.documentVersion();
    const auto document = runtime.documents().getDocument(version.documentId);

    QVERIFY2((!version.documentId.isNull()),
             "the initial untitled session must have a non-null document ID");
    QVERIFY2((version.revision == 0), "the initial untitled session must start at revision zero");
    QVERIFY2((document && document.get().document == version && document.get().path.isEmpty() &&
              document.get().projectName.isEmpty() &&
              document.get().lifecycle == Automation::DocumentLifecycleState::Active &&
              !document.get().busy && document.get().saved),
             "the initial document snapshot must be a clean active untitled session");
}

void DocumentIOTests::newOpenAndImport() {
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    const QStringList replaceOrder{QStringLiteral("generation"), QStringLiteral("reset"),
                                   QStringLiteral("model"), QStringLiteral("loop"),
                                   QStringLiteral("commit")};

    const auto initial = runtime.documentVersion();
    const LoopSettings newLoop(true, 120, 960);
    const auto newDocument = makeDocumentDraft(QStringLiteral("New Lifecycle Track"),
                                               QStringLiteral("new-lifecycle"), newLoop);
    const auto committedNew =
        runtime.documents().commitNewDocument(commandContext(runtime), newDocument);
    const auto afterNew = runtime.documentVersion();
    const auto newSnapshot = runtime.documents().getDocument(afterNew.documentId);
    const auto newHistory = runtime.history().getState(afterNew.documentId);

    QVERIFY2((committedNew && committedNew.get().changed &&
              committedNew.get().previous == initial && committedNew.get().current == afterNew &&
              !afterNew.documentId.isNull() && afterNew.documentId != initial.documentId &&
              afterNew.revision == 0 && !committedNew.get().createdObjects.isEmpty()),
             "commit-new must atomically rotate identity, reset revision, and bind objects");
    QCOMPARE(fixture.host.stateResetCalls, 1);
    QCOMPARE(fixture.host.trace, replaceOrder);
    QVERIFY2((newSnapshot && newSnapshot.get().path.isEmpty() &&
              newSnapshot.get().projectName.isEmpty() && newSnapshot.get().saved && newHistory &&
              !newHistory.get().canUndo && !newHistory.get().canRedo &&
              newHistory.get().onSavePoint && fixture.host.loopSettings == newLoop),
             "commit-new must establish a clean untitled baseline and apply loop state");

    auto emptyImport = makeDocumentDraft(QStringLiteral("unused"), QStringLiteral("empty-import"));
    emptyImport.tracks.clear();
    const auto beforeEmptyImport = runtime.documentVersion();
    const auto noOpImport = runtime.documents().commitImportedDocument(commandContext(runtime),
                                                                       emptyImport, false, false);
    QVERIFY2(
        (noOpImport && !noOpImport.get().changed && runtime.documentVersion() == beforeEmptyImport),
        "an empty import must be a no-op without a revision or History entry");

    const auto importedDocument = makeDocumentDraft(QStringLiteral("Imported Lifecycle Track"),
                                                    QStringLiteral("import-lifecycle"));
    const auto beforeImport = runtime.documentVersion();
    const auto committedImport = runtime.documents().commitImportedDocument(
        commandContext(runtime), importedDocument, false, false);
    const auto afterImport = runtime.documentVersion();
    const auto importHistory = runtime.history().getState(afterImport.documentId);
    const auto importedProject = runtime.project().getProject(afterImport.documentId);
    QVERIFY2((committedImport && committedImport.get().changed &&
              afterImport.documentId == beforeImport.documentId &&
              afterImport.revision == beforeImport.revision + 1 && importHistory &&
              importHistory.get().canUndo && !importHistory.get().onSavePoint && importedProject &&
              importedProject.get().tracks.size() == 2),
             "commit-import must retain identity and create one History/revision change");
    QCOMPARE(fixture.host.stateResetCalls, 1);
    fixture.host.trace.clear();

    const LoopSettings openedLoop(true, 480, 1440);
    auto openedDocument = makeDocumentDraft(QStringLiteral("Opened Lifecycle Track"),
                                            QStringLiteral("open-lifecycle"), openedLoop);
    auto &legacyProperties = openedDocument.tracks.first().clips.first().properties;
    legacyProperties.length = 960;
    legacyProperties.clipStart = 240;
    legacyProperties.clipLen = 1440;
    const QString openedPath = QStringLiteral("fixtures/opened-lifecycle.dspx");
    const auto committedOpen = runtime.documents().commitOpenedDocument(
        commandContext(runtime), openedDocument, openedPath,
        QStringLiteral("opened-lifecycle.dspx"), true);
    const auto afterOpen = runtime.documentVersion();
    const auto openSnapshot = runtime.documents().getDocument(afterOpen.documentId);
    const auto openHistory = runtime.history().getState(afterOpen.documentId);
    const auto openedProject = runtime.project().getProject(afterOpen.documentId);
    const auto staleSnapshot = runtime.documents().getDocument(afterImport.documentId);

    QVERIFY2((committedOpen && committedOpen.get().changed &&
              committedOpen.get().previous == afterImport &&
              committedOpen.get().current == afterOpen &&
              afterOpen.documentId != afterImport.documentId && afterOpen.revision == 0),
             "commit-open must rotate the document generation and reset revision");
    QCOMPARE(fixture.host.stateResetCalls, 2);
    QCOMPARE(fixture.host.trace, replaceOrder);
    QVERIFY2((openSnapshot && openSnapshot.get().path == openedPath &&
              openSnapshot.get().projectName == QStringLiteral("opened-lifecycle.dspx") &&
              openSnapshot.get().saved && openHistory && !openHistory.get().canUndo &&
              !openHistory.get().canRedo && openHistory.get().onSavePoint && openedProject &&
              openedProject.get().tracks.size() == 1 &&
              openedProject.get().tracks.first().clips.size() == 1 &&
              openedProject.get().tracks.first().clips.first().data.properties.length ==
                  legacyProperties.length &&
              openedProject.get().tracks.first().clips.first().data.properties.clipStart ==
                  legacyProperties.clipStart &&
              openedProject.get().tracks.first().clips.first().data.properties.clipLen ==
                  legacyProperties.clipLen &&
              fixture.host.loopSettings == openedLoop && !staleSnapshot &&
              staleSnapshot.getError().code == Automation::AutomationErrorCode::DocumentChanged),
             "commit-open must preserve legacy clip geometry, publish its savepoint, and "
             "reject the old generation");
}

void DocumentIOTests::importedAudioKeepsItsWindowOnTheEffectiveTimeline_data() {
    QTest::addColumn<bool>("importTempo");
    QTest::addColumn<bool>("tempoChange");
    QTest::addColumn<int>("expectedLength");
    QTest::newRow("keep-slower-tempo") << false << false << 240;
    QTest::newRow("cross-tempo-change") << false << true << 360;
    QTest::newRow("adopt-source-tempo") << true << true << 480;
}

void DocumentIOTests::importedAudioKeepsItsWindowOnTheEffectiveTimeline() {
    QFETCH(bool, importTempo);
    QFETCH(bool, tempoChange);
    QFETCH(int, expectedLength);
    AutomationTestSupport::TestRuntime fixture;
    auto &runtime = fixture.runtime();
    auto &model = fixture.model();
    Timeline destination({
        {0, 60.0}
    });
    if (tempoChange)
        destination.addTempo({600, 120.0});
    model.setTimeline(destination);
    const auto before = TestSupport::projectSnapshot(model);

    Automation::DocumentDraftDto source;
    source.timeline.setTempos({
        {0, 120.0}
    });
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.audioPath = QStringLiteral("fixture.wav");
    audio.properties.start = 240;
    audio.properties.clipStart = 240;
    audio.properties.clipLen = 480;
    audio.properties.length = 1200;
    Automation::ClipDraftDto singing;
    singing.properties.start = 1920;
    singing.properties.length = 960;
    singing.properties.clipLen = 960;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Imported");
    track.clips = {audio, singing};
    source.tracks = {track};
    QVERIFY(runtime.documents().commitImportedDocument(commandContext(runtime), source, importTempo,
                                                       false));

    const auto verify = [&] {
        QVERIFY(!model.tracks().isEmpty());
        const auto clips = model.tracks().last()->clips().toList();
        QCOMPARE(clips.size(), 2);
        const auto *clip = dynamic_cast<const AudioClip *>(clips.first());
        QVERIFY(clip);
        QCOMPARE(clip->start() + clip->clipStart(), 480);
        QCOMPARE(clip->clipLen(), expectedLength);
        QCOMPARE(clip->trimStartMs(), 250.0);
        QCOMPARE(clip->playLengthMs(), 500.0);
        QCOMPARE(clip->materialLengthMs(), 1250.0);
        QCOMPARE(clips.last()->start(), 1920);
        QCOMPARE(clips.last()->clipLen(), 960);
    };
    verify();
    QVERIFY(runtime.history().undo(commandContext(runtime)));
    QCOMPARE(TestSupport::projectSnapshot(model), before);
    QVERIFY(runtime.history().redo(commandContext(runtime)));
    verify();

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("imported.dspx"));
    DspxProjectConverter converter;
    QString error;
    QVERIFY2(converter.save(path, &model, error), qPrintable(error));
    AppModel reopened;
    QVERIFY2(converter.load(path, &reopened, error, ImportMode::NewProject), qPrintable(error));
    const auto draft = Automation::documentDraftDto(reopened.takeProjectData());
    QVERIFY(runtime.documents().commitOpenedDocument(commandContext(runtime), draft, path,
                                                     QStringLiteral("imported.dspx"), true));
    verify();
}

void DocumentIOTests::commitObservers() {
    constexpr auto scenario = "document-commit-observers";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    QTemporaryDir directory;
    fixture.host.onCommit = [&](const Automation::DocumentCommitInfo &info) {
        const auto document = runtime.documents().getDocument(info.current.document.documentId);
        const auto history = runtime.history().getState(info.current.document.documentId);
        QVERIFY2((document && history && sameDocument(document.get(), info.current) &&
                  info.current.document == runtime.documentVersion() &&
                  info.current.lifecycle == Automation::DocumentLifecycleState::Active &&
                  info.current.saved == history.get().onSavePoint),
                 "completion observers must read the coherent committed state");
        QVERIFY2((runtime.dispatcher().currentInvocationSource() == info.source &&
                  info.clientId == QStringLiteral("document-observer-client")),
                 "completion must retain the initiating invocation source/client");
        if (info.previous.documentId != info.current.document.documentId) {
            const auto oldDocument = runtime.documents().getDocument(info.previous.documentId);
            QVERIFY2((!oldDocument && oldDocument.getError().code ==
                                          Automation::AutomationErrorCode::DocumentChanged),
                     "the previous generation must be retired before completion");
        }
    };

    auto context = [&] {
        auto value = commandContext(runtime);
        value.source = Automation::InvocationSource::PublicMcp;
        value.clientId = QStringLiteral("document-observer-client");
        return value;
    };
    const auto draft = makeDocumentDraft(QStringLiteral("Observer"), QStringLiteral("observer"));
    const auto initial = runtime.documentVersion();
    const auto created = runtime.documents().commitNewDocument(context(), draft);
    QVERIFY2((created && fixture.host.commits.size() == 1 &&
              fixture.host.commits.last().operationId ==
                  Automation::OperationIds::documents::commit_new &&
              fixture.host.commits.last().previous == initial &&
              fixture.host.commits.last().sourcePath.isEmpty()),
             "new must publish exactly one completion for its new generation");

    const auto sourcePath = directory.filePath(QStringLiteral("original.mid"));
    const auto opened = runtime.documents().commitOpenedDocument(
        context(), draft, {}, QStringLiteral("original.mid"), false, sourcePath);
    QVERIFY2((opened && fixture.host.commits.size() == 2 &&
              fixture.host.commits.last().operationId ==
                  Automation::OperationIds::documents::commit_open &&
              fixture.host.commits.last().sourcePath == sourcePath &&
              fixture.host.commits.last().current.path.isEmpty() &&
              !fixture.host.commits.last().current.saved),
             "non-native open must retain its original source and dirty baseline");

    const auto savedPath = directory.filePath(QStringLiteral("observer-save-as.dspx"));
    QObject saveObserver;
    int savePointNotifications = 0;
    QObject::connect(fixture.history, &HistoryManager::savePointChanged, &saveObserver, [&] {
        ++savePointNotifications;
        const auto document = runtime.documents().getDocument(runtime.documentVersion().documentId);
        QVERIFY2((document && document.get().path == savedPath && document.get().saved &&
                  document.get().projectName == QStringLiteral("observer-save-as.dspx")),
                 "savepoint observers must already see the new save-as identity");
    });
    const auto versionBeforeSave = runtime.documentVersion();
    const auto saved = runtime.documents().saveDocumentAs(context(), savedPath, false);
    const auto resaved = runtime.documents().saveDocument(context(), savedPath);
    QVERIFY2(
        (saved && resaved && fixture.host.commits.size() == 4 &&
         fixture.host.commits.at(2).operationId == Automation::OperationIds::documents::save_as &&
         fixture.host.commits.last().operationId == Automation::OperationIds::documents::save &&
         fixture.host.commits.last().sourcePath == savedPath &&
         runtime.documentVersion() == versionBeforeSave && savePointNotifications == 2),
        "save/save-as must each notify once without advancing the revision");

    auto previewContext = context();
    previewContext.validateOnly = true;
    const auto previewNew = runtime.documents().commitNewDocument(previewContext, draft);
    const auto previewOpen = runtime.documents().commitOpenedDocument(
        previewContext, draft, sourcePath, QStringLiteral("preview.dspx"), true);
    const auto previewSave = runtime.documents().saveDocumentAs(
        previewContext, directory.filePath(QStringLiteral("preview.dspx")), false);
    QVERIFY2((previewNew && previewOpen && previewSave && fixture.host.commits.size() == 4 &&
              runtime.documentVersion() == versionBeforeSave && savePointNotifications == 2),
             "validation must not emit completion or savepoint notifications");
}

void DocumentIOTests::workflowBusyLeaseAcrossReplacement() {
    constexpr auto scenario = "AFC-DOC-LIFECYCLE-WORKFLOW-BUSY";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    const auto original = runtime.documentVersion();
    auto continuation = commandContext(runtime);
    continuation.source = Automation::InvocationSource::PublicMcp;
    const auto admitted = runtime.dispatcher().admitDocumentTask(continuation);
    const bool acquired = runtime.setDocumentBusy(original.documentId, true);
    bool notifiedWhileBusy = false;
    fixture.host.onCommit = [&](const Automation::DocumentCommitInfo &info) {
        notifiedWhileBusy = info.current.busy &&
                            runtime.documentBusy(info.current.document.documentId) &&
                            info.source == continuation.source;
    };
    const auto replacement = runtime.documents().commitOpenedDocument(
        continuation,
        makeDocumentDraft(QStringLiteral("Busy Replacement"), QStringLiteral("busy-replacement")),
        QStringLiteral("fixtures/busy-replacement.dspx"), QStringLiteral("busy-replacement.dspx"),
        true);
    const auto current = runtime.documentVersion();
    const bool busyAfterReplacement = runtime.documentBusy(current.documentId);

    Automation::CommandContext publicMutation{
        .expected = current,
        .source = Automation::InvocationSource::PublicMcp,
    };
    const auto blocked = runtime.timeline().setTempo(publicMutation, 960, 131.0);
    const bool released = runtime.setDocumentBusy(original.documentId, false);
    const auto committed = runtime.timeline().setTempo(publicMutation, 960, 131.0);

    QVERIFY2((admitted && acquired && replacement && current.documentId != original.documentId &&
              notifiedWhileBusy && busyAfterReplacement && released &&
              !runtime.documentBusy(current.documentId) && !blocked &&
              blocked.getError().code == Automation::AutomationErrorCode::Busy && committed),
             "workflow busy must cross task-driven replacement, reject new public mutations, and "
             "remain releasable by its original generation");
}

void DocumentIOTests::failureAndCancellationRollback() {
    constexpr auto scenario = "AFC-DOC-LIFECYCLE-005";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    QTemporaryDir directory;

    const LoopSettings baselineLoop(true, 240, 1200);
    const auto baselineDocument = makeDocumentDraft(
        QStringLiteral("Rollback Baseline"), QStringLiteral("rollback-baseline"), baselineLoop);
    const auto committedBaseline =
        runtime.documents().commitNewDocument(commandContext(runtime), baselineDocument);
    QVERIFY2((bool(committedBaseline)),
             "the rollback fixture must establish its baseline generation");

    const auto savedBaseline = runtime.documents().saveDocument(
        commandContext(runtime), directory.filePath(QStringLiteral("rollback-baseline.dspx")));
    const auto imported = runtime.documents().commitImportedDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Rollback Import"), QStringLiteral("rollback-import")),
        false, false);
    Automation::TrackDraftDto idempotentTrack;
    idempotentTrack.clientRef = QStringLiteral("rollback-idempotent-track");
    idempotentTrack.name = QStringLiteral("Rollback Idempotent Track");
    idempotentTrack.gain = 1.0;
    const auto insertedTrack = runtime.project().insertTrack(
        commandContext(runtime, QStringLiteral("rollback-track-key")), 0, idempotentTrack);
    int taskCancelCount = 0;
    const auto task = runtime.automationTasks().createTask(
        Automation::OperationIds::extract::pitch::start, runtime.documentVersion(), std::nullopt,
        [&taskCancelCount] { ++taskCancelCount; });
    runtime.automationTasks().markRunning(task.taskId);
    const auto beforeFailure = captureState(fixture);
    QVERIFY2((savedBaseline && imported && insertedTrack && beforeFailure.has_value()),
             "the rollback fixture must contain path, History, idempotency, and task state");

    auto invalidDocument = makeDocumentDraft(QStringLiteral("Invalid Replacement"),
                                             QStringLiteral("invalid-replacement"));
    invalidDocument.tracks.first().colorIndex = -1;
    const auto invalidReplacement = runtime.documents().commitOpenedDocument(
        commandContext(runtime), invalidDocument, QStringLiteral("fixtures/invalid.dspx"),
        QStringLiteral("invalid.dspx"), true);
    const auto afterValidationFailure = captureState(fixture);
    QVERIFY2(
        (!invalidReplacement &&
         invalidReplacement.getError().code == Automation::AutomationErrorCode::InvalidArgument &&
         invalidReplacement.getError().operationId ==
             Automation::OperationIds::documents::commit_open &&
         beforeFailure && afterValidationFailure &&
         sameState(*beforeFailure, *afterValidationFailure)),
        "replacement validation failure must preserve the complete active generation");

    auto unsupportedContext = commandContext(runtime, QStringLiteral("replace-key"));
    const auto unsupportedReplacement = runtime.documents().commitNewDocument(
        unsupportedContext, makeDocumentDraft(QStringLiteral("Rejected Replacement"),
                                              QStringLiteral("rejected-replacement")));
    const auto afterUnsupportedRequest = captureState(fixture);
    QVERIFY2((!unsupportedReplacement &&
              unsupportedReplacement.getError().code ==
                  Automation::AutomationErrorCode::InvalidArgument &&
              beforeFailure && afterUnsupportedRequest &&
              sameState(*beforeFailure, *afterUnsupportedRequest)),
             "a rejected replacement request must not disturb any generation-owned state");

    ControlledPreparationGate gate;
    int forwardedCommits = 0;
    const auto wouldCommit = [&forwardedCommits] { ++forwardedCommits; };
    const bool deliveredFailure = gate.deliver(PreparationOutcome::Failed, wouldCommit);
    const auto afterPreparationFailure = captureState(fixture);
    const bool deliveredCancellation = gate.deliver(PreparationOutcome::Canceled, wouldCommit);
    const auto afterCancellation = captureState(fixture);
    QVERIFY2((!deliveredFailure && !deliveredCancellation && gate.completionCount == 2 &&
              gate.commitCount == 0 && forwardedCommits == 0 && beforeFailure &&
              afterPreparationFailure && afterCancellation &&
              sameState(*beforeFailure, *afterPreparationFailure) &&
              sameState(*beforeFailure, *afterCancellation)),
             "host parse failure and user cancellation must stop before the commit point");

    const auto preparedAgainst = runtime.documentVersion();
    const auto interveningEdit = runtime.timeline().setTempo(commandContext(runtime), 960, 132.0);
    const auto beforeRevisionFailure = captureState(fixture);
    Automation::CommandContext staleContext{
        .expected = preparedAgainst,
        .source = Automation::InvocationSource::Test,
    };
    const auto staleCommit = runtime.documents().commitOpenedDocument(
        staleContext,
        makeDocumentDraft(QStringLiteral("Stale Prepared Project"),
                          QStringLiteral("stale-prepared")),
        QStringLiteral("fixtures/stale.dspx"), QStringLiteral("stale.dspx"), true);
    const auto afterRevisionFailure = captureState(fixture);
    QVERIFY2((interveningEdit && !staleCommit &&
              staleCommit.getError().code == Automation::AutomationErrorCode::RevisionConflict &&
              beforeRevisionFailure && afterRevisionFailure &&
              sameState(*beforeRevisionFailure, *afterRevisionFailure)),
             "a prepared replacement with a stale base revision must roll back completely");

    QVERIFY2((taskCancelCount == 0),
             "failed/canceled replacement attempts must preserve the active task state");
}

void DocumentIOTests::saveAndSaveAs() {
    constexpr auto scenario = "AFC-DOC-LIFECYCLE-007";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    QTemporaryDir directory;

    const auto committedNew = runtime.documents().commitNewDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Save Baseline"), QStringLiteral("save-baseline")));
    const auto imported = runtime.documents().commitImportedDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Dirty Before Save As"),
                          QStringLiteral("dirty-before-save-as")),
        false, false);
    const auto dirtyVersion = runtime.documentVersion();
    const auto dirtySnapshot = runtime.documents().getDocument(dirtyVersion.documentId);
    const auto firstPath = directory.filePath(QStringLiteral("first-save-as.dspx"));
    const auto revisionDuringSaveDialog =
        runtime.timeline().setTempo(commandContext(runtime), 960, 128.0);
    const auto confirmedVersion = runtime.documentVersion();
    const auto saveContext = runtime.documentWorkflowCommitContext(dirtyVersion);
    const auto saveAs =
        saveContext
            ? runtime.documents().saveDocument(saveContext.get(), firstPath)
            : Automation::AutomationResult<Automation::MutationResult>(saveContext.getError());
    const auto afterSaveAs = runtime.documents().getDocument(dirtyVersion.documentId);
    const auto modelAtConfirmation =
        QJsonDocument(TestSupport::projectSnapshot(fixture.model)).toJson(QJsonDocument::Compact);

    QVERIFY2((committedNew && imported && dirtySnapshot && !dirtySnapshot.get().saved &&
              revisionDuringSaveDialog && saveContext && saveAs &&
              runtime.documentVersion() == confirmedVersion && fixture.host.saveCalls == 1 &&
              afterSaveAs && afterSaveAs.get().path == firstPath &&
              afterSaveAs.get().projectName == QStringLiteral("first-save-as.dspx") &&
              afterSaveAs.get().saved && fixture.host.lastSavedModel == modelAtConfirmation),
             "save-as must commit the current same-generation state after path "
             "confirmation");

    const auto savedModel = fixture.host.lastSavedModel;
    const auto edited = runtime.timeline().setTempo(commandContext(runtime), 1920, 132.0);
    const auto versionBeforeSave = runtime.documentVersion();
    const auto modelAfterConfirmation =
        QJsonDocument(TestSupport::projectSnapshot(fixture.model)).toJson(QJsonDocument::Compact);
    const auto save = runtime.documents().saveDocument(commandContext(runtime), firstPath);
    const auto afterSave = runtime.documents().getDocument(versionBeforeSave.documentId);
    QVERIFY2((edited && savedModel != modelAfterConfirmation && save &&
              runtime.documentVersion() == versionBeforeSave && fixture.host.saveCalls == 2 &&
              afterSave && afterSave.get().path == firstPath && afterSave.get().saved),
             "saving an existing path must preserve identity/revision and advance "
             "savepoint only");

    const auto editedAgain = runtime.timeline().setTempo(commandContext(runtime), 1920, 136.0);
    const auto beforeFailedSave = captureState(fixture);
    const auto failedVersion = runtime.documentVersion();
    fixture.host.saveSucceeds = false;
    const auto failedPath = directory.filePath(QStringLiteral("failed-save-as.dspx"));
    const auto failedSave = runtime.documents().saveDocument(commandContext(runtime), failedPath);
    const auto afterFailedSave = captureState(fixture);
    QVERIFY2((editedAgain && !failedSave &&
              failedSave.getError().code == Automation::AutomationErrorCode::IoError &&
              failedSave.getError().operationId == Automation::OperationIds::documents::save &&
              beforeFailedSave && afterFailedSave &&
              sameState(*beforeFailedSave, *afterFailedSave)),
             "save I/O failure must leave document, path, and savepoint unchanged");

    fixture.host.saveSucceeds = true;
    const auto retriedSave = runtime.documents().saveDocument(commandContext(runtime), failedPath);
    const auto afterRetry = runtime.documents().getDocument(failedVersion.documentId);
    QVERIFY2((retriedSave && runtime.documentVersion() == failedVersion &&
              fixture.host.saveCalls == 4 && afterRetry && afterRetry.get().path == failedPath &&
              afterRetry.get().projectName == QStringLiteral("failed-save-as.dspx") &&
              afterRetry.get().saved),
             "a failed save must be safely retryable");

    const auto exclusivePath = directory.filePath(QStringLiteral("exclusive-save-as.dspx"));
    const auto exclusiveSave =
        runtime.documents().saveDocumentAs(commandContext(runtime), exclusivePath, false);
    QFile exclusiveTarget(exclusivePath);
    const auto exclusiveReadable = exclusiveTarget.open(QIODevice::ReadOnly);
    const auto exclusiveContents = exclusiveTarget.readAll();
    QVERIFY2((exclusiveSave && exclusiveReadable && exclusiveContents == "project"),
             "reject-overwrite save-as must publish a completed staging file once");

    const auto racedPath = directory.filePath(QStringLiteral("raced-save-as.dspx"));
    fixture.host.duringSerialize = [&] {
        QFile file(racedPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(file.write("external"), 8);
    };
    const auto beforeRace = captureState(fixture);
    const auto racedSave =
        runtime.documents().saveDocumentAs(commandContext(runtime), racedPath, false);
    fixture.host.duringSerialize = {};
    const auto afterRace = captureState(fixture);
    QFile racedTarget(racedPath);
    const auto racedReadable = racedTarget.open(QIODevice::ReadOnly);
    const auto racedContents = racedTarget.readAll();
    QVERIFY2((!racedSave &&
              racedSave.getError().code == Automation::AutomationErrorCode::OverwriteDenied &&
              racedReadable && racedContents == "external" && beforeRace && afterRace &&
              sameState(*beforeRace, *afterRace)),
             "reject-overwrite save-as must not replace a target created during serialization");
}

void DocumentIOTests::projectConflictsPreserveBothVersions() {
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    auto &documents = runtime.documents();
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("original.dspx"));
    const auto other = directory.filePath(QStringLiteral("copy.dspx"));
    QFile file(path);
    const auto rewrite = [&](const QByteArray &content) {
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(content), content.size());
        file.close();
    };
    const auto verifyContents = [&](const QByteArray &expected) {
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), expected);
        file.close();
    };
    rewrite("initial");
    const auto draft = makeDocumentDraft(QStringLiteral("Original"), QStringLiteral("open"));
    const auto input = FileSystem::FileVersion::read(path);
    QVERIFY(documents.commitOpenedDocument(commandContext(runtime), draft, path,
                                           QStringLiteral("original.dspx"), true, path, input));
    QVERIFY(runtime.timeline().setTempo(commandContext(runtime), 960, 128.0));
    const auto before = captureState(fixture);
    QVERIFY(before && !before->document.saved);

    // Same inode, byte count and timestamp. Only the digest distinguishes this edit.
    const auto modified = QFileInfo(path).lastModified();
    rewrite("changed");
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(modified, QFileDevice::FileModificationTime));
    file.close();
    QCOMPARE(QFileInfo(path).lastModified(), modified);
    const auto context = commandContext(runtime);
    const auto rejected = documents.saveDocument(context, path);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
    QVERIFY(!documents.saveDocumentAs(context, path, true));
    verifyContents("changed");

    const auto confirmed = FileSystem::FileVersion::read(path);
    rewrite("revised");
    QVERIFY(!documents.saveDocument(context, path, true, confirmed));
    verifyContents("revised");
    QVERIFY(file.remove());
    QVERIFY(!documents.saveDocument(context, path));
    QVERIFY(!file.exists());
    const auto afterConflicts = captureState(fixture);
    QVERIFY(afterConflicts && sameState(*before, *afterConflicts));

    // Confirming recreation covers only an absent target, even if a replacement looks identical.
    const auto missing = FileSystem::FileVersion::read(path);
    rewrite("revised");
    QVERIFY(!documents.saveDocument(context, path, true, missing));
    QVERIFY(documents.saveDocument(context, path, true, FileSystem::FileVersion::read(path)));
    verifyContents("project");
    QVERIFY(fixture.history->isOnSavePoint());
    QVERIFY(documents.saveDocument(context, path));

    QSaveFile replacement(path);
    QVERIFY(replacement.open(QIODevice::WriteOnly));
    QCOMPARE(replacement.write("project"), 7);
    QVERIFY(replacement.commit());
    QVERIFY(!documents.saveDocument(context, path));
    QVERIFY(documents.saveDocumentAs(context, other, false));
    QCOMPARE(runtime.documentPath(), other);
    QVERIFY(documents.saveDocument(context, other));
    verifyContents("project");
}

void DocumentIOTests::saveRechecksTargetAndOwnershipAfterSerialization() {
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    auto &documents = runtime.documents();
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("occupied.dspx"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("initial"), 7);
    file.close();
    const auto draft = makeDocumentDraft(QStringLiteral("First"), QStringLiteral("first"));
    QVERIFY(documents.commitNewDocument(commandContext(runtime), draft));
    QVERIFY(runtime.timeline().setTempo(commandContext(runtime), 960, 128.0));
    const auto context = commandContext(runtime);
    const auto before = captureState(fixture);
    QVERIFY(before);

    const auto input = FileSystem::FileVersion::read(path);
    fixture.host.duringSerialize = [&] {
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("changed"), 7);
        file.close();
    };
    const auto raced = documents.saveDocumentAs(context, path, true, input);
    QVERIFY(!raced);
    QCOMPARE(raced.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
    const auto latest = FileSystem::FileVersion::read(path);
    fixture.host.duringSerialize = [&] { fixture.host.claimedPath = path; };
    const auto occupied = documents.saveDocumentAs(context, path, true, latest);
    QVERIFY(!occupied);
    QCOMPARE(occupied.getError().fieldPath, QStringLiteral("path"));
    const auto opened =
        documents.commitOpenedDocument(context, draft, path, {}, true, path, latest);
    QVERIFY(!opened);
    QCOMPARE(opened.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
    QVERIFY(!documents.saveDocument(context, path, true, latest));
    const auto after = captureState(fixture);
    QVERIFY(after && sameState(*before, *after));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArrayLiteral("changed"));
}

void DocumentIOTests::generationCleanup() {
    constexpr auto scenario = "AFC-DOC-LIFECYCLE-008";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;

    const auto committedNew = runtime.documents().commitNewDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Cleanup Baseline"), QStringLiteral("cleanup-baseline")));
    const auto firstImportDraft = makeDocumentDraft(QStringLiteral("Cleanup Import One"),
                                                    QStringLiteral("cleanup-import-one"));
    const auto firstImport = runtime.documents().commitImportedDocument(
        commandContext(runtime), firstImportDraft, false, false);
    Automation::TrackDraftDto idempotentTrack;
    idempotentTrack.clientRef = QStringLiteral("generation-track");
    idempotentTrack.name = QStringLiteral("Generation Track");
    idempotentTrack.gain = 1.0;
    const auto firstInsert = runtime.project().insertTrack(
        commandContext(runtime, QStringLiteral("generation-key")), 0, idempotentTrack);
    const auto secondImport = runtime.documents().commitImportedDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Cleanup Import Two"),
                          QStringLiteral("cleanup-import-two")),
        false, false);
    const auto undo = runtime.history().undo(commandContext(runtime));
    const auto historyBefore = runtime.history().getState(runtime.documentVersion().documentId);

    int runningTaskCancelCount = 0;
    const auto runningTask = runtime.automationTasks().createTask(
        Automation::OperationIds::extract::pitch::start, runtime.documentVersion(), std::nullopt,
        [&runningTaskCancelCount] { ++runningTaskCancelCount; });
    runtime.automationTasks().markRunning(runningTask.taskId);
    const auto terminalTask = runtime.automationTasks().createTask(
        Automation::OperationIds::exports::audio::start, runtime.documentVersion());
    runtime.automationTasks().markRunning(terminalTask.taskId);
    Automation::MutationResult terminalMutation;
    terminalMutation.previous = runtime.documentVersion();
    terminalMutation.current = runtime.documentVersion();
    QVERIFY(runtime.automationTasks().beginCommitting(terminalTask.taskId));
    QVERIFY(runtime.automationTasks().succeed(terminalTask.taskId, terminalMutation));

    const auto oldVersion = runtime.documentVersion();
    const auto notificationCount = fixture.host.replacementNotifications.size();
    const auto replacement = runtime.documents().commitOpenedDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Cleanup Replacement"),
                          QStringLiteral("cleanup-replacement")),
        QStringLiteral("fixtures/cleanup-replacement.dspx"),
        QStringLiteral("cleanup-replacement.dspx"), true);
    const auto newVersion = runtime.documentVersion();
    const auto historyAfter = runtime.history().getState(newVersion.documentId);
    const auto idempotencyAfter = runtime.dispatcher().dispatchDocumentQuery<qsizetype>(
        Automation::OperationIds::documents::get, newVersion.documentId,
        [](Automation::DocumentSession &session) {
            return Automation::AutomationResult<qsizetype>(session.idempotencyStore().size());
        });
    const auto oldDocument = runtime.documents().getDocument(oldVersion.documentId);
    const auto oldTaskFromOldGeneration =
        runtime.tasks().getTask(oldVersion.documentId, runningTask.taskId);
    const auto oldTaskFromNewGeneration =
        runtime.tasks().getTask(newVersion.documentId, runningTask.taskId);

    QVERIFY2((committedNew && firstImport && firstInsert && secondImport && undo && historyBefore &&
              historyBefore.get().canUndo && historyBefore.get().canRedo),
             "the cleanup fixture must contain both History branches before replacement");
    QVERIFY2((replacement && newVersion.documentId != oldVersion.documentId &&
              newVersion.revision == 0 && historyAfter && !historyAfter.get().canUndo &&
              !historyAfter.get().canRedo && historyAfter.get().onSavePoint && idempotencyAfter &&
              idempotencyAfter.get() == 0 && runningTaskCancelCount == 1 &&
              fixture.host.replacementNotifications.size() == notificationCount + 1 &&
              fixture.host.replacementNotifications.last() == oldVersion.documentId),
             "successful replacement must clear History, idempotency, and task generation "
             "state");
    QVERIFY2(
        (!oldDocument &&
         oldDocument.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
         !oldTaskFromOldGeneration &&
         oldTaskFromOldGeneration.getError().code ==
             Automation::AutomationErrorCode::DocumentChanged &&
         !oldTaskFromNewGeneration &&
         oldTaskFromNewGeneration.getError().code == Automation::AutomationErrorCode::NotFound),
        "old document/task identities must not be observable from the new generation");
    const auto expired = runtime.tasks().getTask(oldVersion.documentId, terminalTask.taskId);
    QVERIFY(!expired);
    QCOMPARE(expired.getError().code, Automation::AutomationErrorCode::DocumentChanged);
    QVERIFY(!runtime.tasks().getTask(newVersion.documentId, terminalTask.taskId));

    const auto reusedKey = runtime.project().insertTrack(
        commandContext(runtime, QStringLiteral("generation-key")), 0, idempotentTrack);
    QVERIFY2((reusedKey && reusedKey.get().changed &&
              runtime.documentVersion().documentId == newVersion.documentId &&
              runtime.documentVersion().revision == 1),
             "an idempotency key from the old generation must be reusable after "
             "replacement");
}

void DocumentIOTests::oldIdCollisionAndErrorPriority() {
    constexpr auto collisionScenario = "AFC-DOC-LIFECYCLE-009";
    Automation::DocumentSession currentSession(nullptr, nullptr);
    Automation::SingleDocumentSessionResolver resolver(currentSession);
    Automation::SingleWindowContext window;
    Automation::AutomationDispatcher dispatcher(resolver, window);
    const auto oldDocument = Automation::DocumentId::create();
    const GenerationObjectIndex index{oldDocument, currentSession.documentId(), 37};
    Automation::CommandContext oldContext{
        .expected = {oldDocument, currentSession.revision()},
        .source = Automation::InvocationSource::Test,
    };
    bool objectLookupAttempted = false;
    const auto collision = dispatcher.dispatchDocumentCommand(
        Automation::OperationIds::tracks::set_color, oldContext,
        [&index, &objectLookupAttempted](Automation::DocumentSession &session, const bool) {
            objectLookupAttempted = true;
            if (!index.contains(session.documentId(), index.collidingObjectId)) {
                return Automation::AutomationResult<Automation::MutationResult>(
                    Automation::AutomationError::notFound(
                        {Automation::ObjectKind::Track, index.collidingObjectId},
                        QStringLiteral("controlled object is missing")));
            }
            Automation::MutationResult result;
            result.previous = session.version();
            result.current = session.version();
            return Automation::AutomationResult<Automation::MutationResult>(result);
        });
    QVERIFY2((index.contains(oldDocument, 37) && index.contains(currentSession.documentId(), 37) &&
              !collision &&
              collision.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
              collision.getError().operationId == Automation::OperationIds::tracks::set_color &&
              !objectLookupAttempted),
             "DocumentId must reject a stale generation before a colliding integer "
             "object ID");

    constexpr auto priorityScenario = "AFC-DOC-LIFECYCLE-010";
    LifecycleFixture fixture;
    auto &runtime = fixture.runtime;
    const auto committedNew = runtime.documents().commitNewDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Priority Old Track"), QStringLiteral("priority-old")));
    const auto oldVersion = runtime.documentVersion();
    const auto replacement = runtime.documents().commitOpenedDocument(
        commandContext(runtime),
        makeDocumentDraft(QStringLiteral("Priority Current Track"),
                          QStringLiteral("priority-current")),
        QStringLiteral("fixtures/priority-current.dspx"), QStringLiteral("priority-current.dspx"),
        true);
    const auto currentVersion = runtime.documentVersion();
    const auto currentProject = runtime.project().getProject(currentVersion.documentId);
    QVERIFY2(
        (committedNew && replacement && currentProject && !currentProject.get().tracks.isEmpty()),
        "the error-priority fixture must have a current track");
    if (!currentProject || currentProject.get().tracks.isEmpty())
        return;

    const auto currentTrackId = currentProject.get().tracks.first().id;
    Automation::CommandContext oldGenerationContext{
        .expected = oldVersion,
        .source = Automation::InvocationSource::Test,
    };
    const auto documentError =
        runtime.project().setTrackColor(oldGenerationContext, currentTrackId, -1);

    Automation::CommandContext staleRevisionContext{
        .expected = {currentVersion.documentId, currentVersion.revision + 1},
        .source = Automation::InvocationSource::Test,
    };
    const auto unknownTrackId = Automation::TrackId(std::numeric_limits<int>::max());
    const auto revisionError =
        runtime.project().setTrackColor(staleRevisionContext, unknownTrackId, -1);
    const auto objectError =
        runtime.project().setTrackColor(commandContext(runtime), unknownTrackId, -1);
    const auto domainError =
        runtime.project().setTrackColor(commandContext(runtime), currentTrackId, -1);

    QVERIFY2((!documentError &&
              documentError.getError().code == Automation::AutomationErrorCode::DocumentChanged &&
              !revisionError &&
              revisionError.getError().code == Automation::AutomationErrorCode::RevisionConflict &&
              !objectError &&
              objectError.getError().code == Automation::AutomationErrorCode::NotFound &&
              !domainError &&
              domainError.getError().code == Automation::AutomationErrorCode::InvalidArgument),
             "errors must be ordered as document, revision, object, then domain validation");
    QVERIFY2((documentError.getError().operationId == Automation::OperationIds::tracks::set_color &&
              revisionError.getError().operationId == Automation::OperationIds::tracks::set_color &&
              objectError.getError().operationId == Automation::OperationIds::tracks::set_color &&
              domainError.getError().operationId == Automation::OperationIds::tracks::set_color),
             "every prioritized error must retain the centralized operation ID");
}
