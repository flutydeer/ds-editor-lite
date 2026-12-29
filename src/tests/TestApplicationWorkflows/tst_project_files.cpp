#include "tst_application_workflows.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/FileAutomationAdapter.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Controller/DocumentWorkflow/IProjectLoadSession.h"
#include "Controller/Tasks/OpenDspxProjectTask.h"
#include "Model/AppOptions/AppOptions.h"
#include "Modules/ProjectFormats/LibreSVIPFormatHandler.h"
#include "UI/Window/DocumentWindowManager.h"
#include "TestSupport/WaveFixture.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectConverters/MidiConverter.h>
#include <lite/ProjectConverters/LibreSVIPConverter.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/SynthrtEngine/SynthrtEngine.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QPointer>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QTest>

#include <atomic>
#include <memory>

namespace {
    class ProjectParsePause final {
    public:
        explicit ProjectParsePause(const bool enabled) {
            if (!enabled)
                return;
            QObject::connect(taskManager, &TaskManager::taskChanged, &observations,
                             [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                                 auto *candidate = dynamic_cast<OpenDspxProjectTask *>(task);
                                 if (change != TaskManager::Added || !candidate)
                                     return;
                                 worker = candidate;
                                 QObject::connect(
                                     candidate, &Task::statusUpdated, &observations,
                                     [&](const TaskStatus &) {
                                         if (!paused.exchange(true)) {
                                             entered.release();
                                             release.acquire();
                                         }
                                     },
                                     Qt::DirectConnection);
                             });
        }

        ~ProjectParsePause() {
            resume();
            if (worker)
                taskManager->terminateTask(worker);
            const bool finished = QTest::qWaitFor([&] { return !worker; }, 10000);
            QTest::qVerify(finished, "load released", "finish the project worker", __FILE__,
                           __LINE__);
        }

        void resume() {
            release.release();
        }

        QSemaphore entered;
        QPointer<OpenDspxProjectTask> worker;

    private:
        QObject observations;
        QSemaphore release;
        std::atomic_bool paused = false;
    };
}

void ApplicationWorkflowTests::publicOpensKeepResultsAfterTemporaryDocumentsClose_data() {
    QTest::addColumn<bool>("mcp");
    QTest::newRow("mcp") << true;
    QTest::newRow("json-rpc") << false;
}

void ApplicationWorkflowTests::publicOpensKeepResultsAfterTemporaryDocumentsClose() {
    using namespace Automation;
    QTemporaryDir files;
    QVERIFY(files.isValid());
    QFile broken(files.filePath(QStringLiteral("broken.dspx")));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    QCOMPARE(broken.write("{"), 1);
    broken.close();
    DocumentWindowManager windows(*context);
    windows.createDocument();
    PublicAutomationHostServices services = createPublicAutomationHostServices(
        runtime(), context->m_appModel, &SynthrtEngine::instance());
    services.hostMode = QStringLiteral("headless");
    windows.configureAutomation(services);
    AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    AutomationFileGuard guard;
    QVERIFY(guard.setConfiguredRoots({files.path()}));
    AdmissionController admission;
    PublicAutomationRegistry registry(runtime(), access, guard, admission, services);
    QFETCH(bool, mcp);
    const PublicInvocationContext caller{
        .clientId = QStringLiteral("open-client"),
        .source = mcp ? InvocationSource::PublicMcp : InvocationSource::PublicJsonRpc};
    const auto original = runtime().documentVersion();
    const auto open = [&](const QString &path) {
        return registry.invoke(QStringLiteral("documents.open"), {{"path", path}}, caller);
    };
    const auto lookup = [](const QJsonObject &accepted) {
        const auto document = accepted.value("document").toObject();
        return QJsonObject{{"scope", "document"},
                           {"document_id", document.value("document_id")},
                           {"task_id", accepted.value("task_id")}};
    };
    const auto query = [&](const QJsonObject &args) {
        return registry.invoke(QStringLiteral("tasks.get"), args, caller);
    };
    QJsonObject first;
    enum class Action { Wait, Cancel, Edit };
    for (const auto action : {Action::Wait, Action::Wait, Action::Cancel, Action::Edit}) {
        const auto accepted = open(broken.fileName());
        QVERIFY2(accepted, qPrintable(accepted ? QString() : accepted.getError().message));
        const auto args = lookup(accepted.get());
        const auto id = DocumentId::fromString(args.value("document_id").toString());
        QVERIFY(!id.isNull() && id != original.documentId);
        const QPointer<CoreRuntime> pending(services.findDocument(id));
        QVERIFY(pending);
        QVERIFY(query(args));
        if (first.isEmpty()) {
            first = args;
            const auto samePath = open(broken.fileName());
            QVERIFY(samePath);
            QCOMPARE(lookup(samePath.get()), args);
        }
        if (action == Action::Cancel)
            QVERIFY(registry.invoke(QStringLiteral("tasks.cancel"), args, caller));
        if (action == Action::Edit) {
            const SingletonRegistry::Scope scope(ObjectContext::of(pending));
            const auto *model = windows.find(id)->context->m_appModel;
            const auto target = TrackId(model->tracks().first()->id());
            QVERIFY(pending->project().renameTrack({.expected = pending->documentVersion()},
                                                    target, QStringLiteral("Keep this edit")));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!services.findOpenPath(broken.fileName()), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        if (action == Action::Edit) {
            QVERIFY(pending && windows.find(id));
            QCOMPARE(windows.find(id)->context->m_appModel->tracks().first()->name(),
                     QStringLiteral("Keep this edit"));
            QVERIFY(services.closeDocument(*pending, true));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!pending, 10000);
        QCOMPARE(services.documentStatus().size(), 1);
        QVERIFY(runtime().automationTasks().list(id).isEmpty());
        const auto completed = query(args);
        QVERIFY2(completed, qPrintable(completed ? QString() : completed.getError().message));
        QVERIFY(completed.get().value("document").isNull());
        QCOMPARE(completed.get().value("created_by_client_id").toString(), caller.clientId);
        QCOMPARE(completed.get().value("state").toString(),
                 action == Action::Cancel ? QStringLiteral("canceled") : QStringLiteral("failed"));
        if (action != Action::Cancel)
            QVERIFY(!completed.get().value("error").toObject().isEmpty());
        auto wrong = args;
        wrong.insert("document_id", original.documentId.toString());
        QVERIFY(!query(wrong));
        if (first != args) {
            wrong.insert("document_id", first.value("document_id"));
            QVERIFY(!query(wrong));
        }
    }
    QVERIFY(!registry.invoke(QStringLiteral("tasks.cancel"), first, caller));
    QVERIFY(!query({{"scope", "application"}, {"task_id", first.value("task_id")}}));
    access.update(AutomationWire::ControlLevel::L1);
    const auto denied = query(first);
    QVERIFY(!denied);
    QCOMPARE(denied.getError().code, AutomationErrorCode::PermissionDenied);
    access.update(AutomationWire::ControlLevel::L3);
    QVERIFY(query(first));

    AppModel source;
    QVERIFY(source.appendTrack(new Track));
    DspxProjectConverter converter;
    QString error;
    const auto valid = files.filePath(QStringLiteral("valid.dspx"));
    QVERIFY2(converter.save(valid, &source, error), qPrintable(error));
    const auto accepted = open(valid);
    QVERIFY(accepted);
    const auto args = lookup(accepted.get());
    const auto succeeded = [&] {
        const auto status = query(args);
        return status && status.get().value("state") == "succeeded";
    };
    QTRY_VERIFY_WITH_TIMEOUT(succeeded(), 10000);
    const auto result = query(args).get().value("result").toObject();
    const auto current = result.value("current").toObject();
    const auto id = DocumentId::fromString(current.value("document_id").toString());
    QVERIFY(!id.isNull() && id.toString() != args.value("document_id").toString());
    auto *opened = services.findDocument(id);
    QVERIFY(opened && services.closeDocument(*opened, true));
    QTRY_COMPARE(windows.documents().size(), size_t(1));
    QCOMPARE(runtime().documentVersion(), original);
}

void ApplicationWorkflowTests::projectBatchImportUsesRealLoaders_data() {
    QTest::addColumn<int>("invalidItems");
    QTest::addColumn<bool>("bestEffort");
    QTest::addColumn<QString>("changeAfterAdmission");
    QTest::addColumn<QString>("sourceVariant");
    QTest::newRow("midi-and-dspx") << 0 << false << QString{} << QString{};
    QTest::newRow("independent-relocated-audio-origins")
        << 0 << false << QString{} << QStringLiteral("relocated-audio");
    QTest::newRow("audio-from-different-tempos-keeps-document-tempo")
        << 0 << false << QString{} << QStringLiteral("keep-document-tempo");
    QTest::newRow("best-effort-empty-project") << 0 << true << QString{} << QStringLiteral("empty");
    QTest::newRow("atomic-failure") << 1 << false << QString{} << QStringLiteral("content");
    QTest::newRow("best-effort") << 1 << true << QString{} << QStringLiteral("content");
    QTest::newRow("best-effort-all-failed") << 2 << true << QString{} << QStringLiteral("content");
    QTest::newRow("atomic-unsupported-format")
        << 1 << false << QString{} << QStringLiteral("extension");
    QTest::newRow("best-effort-unsupported-format")
        << 1 << true << QString{} << QStringLiteral("extension");
    QTest::newRow("atomic-missing-source") << 1 << false << QString{} << QStringLiteral("missing");
    QTest::newRow("best-effort-missing-source")
        << 1 << true << QString{} << QStringLiteral("missing");
    QTest::newRow("best-effort-all-sources-missing")
        << 2 << true << QString{} << QStringLiteral("missing");
    QTest::newRow("atomic-source-changed") << 0 << false << QStringLiteral("source") << QString{};
    QTest::newRow("best-effort-source-changed")
        << 0 << true << QStringLiteral("source") << QString{};
    QTest::newRow("document-edited-before-commit")
        << 0 << false << QStringLiteral("document") << QString{};
    QTest::newRow("cancel-after-first-item-loaded")
        << 0 << false << QStringLiteral("cancel-running") << QString{};
}

void ApplicationWorkflowTests::projectBatchImportUsesRealLoaders() {
    QFETCH(int, invalidItems);
    QFETCH(bool, bestEffort);
    QFETCH(QString, changeAfterAdmission);
    QFETCH(QString, sourceVariant);
    const bool cancelRunning = changeAfterAdmission == QStringLiteral("cancel-running");
    const bool keepDocumentTempo = sourceVariant == QStringLiteral("keep-document-tempo");
    const bool relativeAudio = sourceVariant == QStringLiteral("relocated-audio") ||
                               keepDocumentTempo;
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto retainFailedInput = qScopeGuard([&] {
        if (relativeAudio && QTest::currentTestFailed())
            files.setAutoRemove(false);
    });
    const auto releaseAudio = qScopeGuard([&] {
        if (!relativeAudio)
            return;
        QVERIFY(runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    });
    const auto dspx = files.filePath(QStringLiteral("source.dspx"));
    auto midi = files.filePath(QStringLiteral("source.mid"));
    QString error;
    DspxProjectConverter dspxConverter;
    MidiConverter midiConverter;
    QVERIFY2(dspxConverter.save(dspx, context->m_appModel, error), qPrintable(error));
    QVERIFY2(midiConverter.save(midi, context->m_appModel, error), qPrintable(error));
    if (sourceVariant == QStringLiteral("empty")) {
        AppModel empty;
        empty.setTimeline(context->m_appModel->timeline());
        QVERIFY2(dspxConverter.save(dspx, &empty, error), qPrintable(error));
    }
    if (sourceVariant == QStringLiteral("extension")) {
        const auto unsupported = files.filePath(QStringLiteral("source.unsupported"));
        QVERIFY(QFile::rename(midi, unsupported));
        midi = unsupported;
    } else if (sourceVariant == QStringLiteral("missing")) {
        QVERIFY(QFile::remove(midi));
    } else if (invalidItems > 0) {
        QFile broken(midi);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(broken.write("invalid midi"), qint64(12));
    }
    if (invalidItems > 1 && sourceVariant == QStringLiteral("missing")) {
        QVERIFY(QFile::remove(dspx));
    } else if (invalidItems > 1) {
        QFile broken(dspx);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(broken.write("invalid project"), qint64(15));
    }
    QStringList audioProjects;
    QStringList audioPaths;
    if (relativeAudio) {
        context->m_appModel->setTimeline(Timeline({{0, 60.0}, {600, 120.0}}));
        for (int index = 0; index < 2; ++index) {
            const auto originalDirectory = files.filePath(QStringLiteral("original/%1").arg(index));
            const auto relocatedDirectory =
                files.filePath(QStringLiteral("relocated/%1").arg(index));
            QVERIFY(QDir().mkpath(QDir(originalDirectory).filePath(QStringLiteral("media"))));
            QVERIFY(QDir().mkpath(QDir(relocatedDirectory).filePath(QStringLiteral("media"))));
            const auto originalAudio =
                QDir(originalDirectory).filePath(QStringLiteral("media/reference.wav"));
            const auto relocatedAudio =
                QDir(relocatedDirectory).filePath(QStringLiteral("media/reference.wav"));
            QVERIFY(
                TestSupport::writeWave(originalAudio, QVector<float>(48000 * (index + 1), 0.125f)));
            AppModel source;
            source.setTimeline(Timeline({{0, index == 0 ? 120.0 : 60.0}}));
            auto *track = new Track;
            track->setName(QStringLiteral("Audio source %1").arg(index));
            auto *clip = new AudioClip;
            clip->setPath(originalAudio);
            clip->setStart(240);
            clip->setClipStart(240);
            clip->setLength(960);
            clip->setClipLen(480);
            track->insertClip(clip);
            QVERIFY(source.appendTrack(track));
            const auto originalProject =
                QDir(originalDirectory).filePath(QStringLiteral("source.dspx"));
            const auto relocatedProject =
                QDir(relocatedDirectory).filePath(QStringLiteral("source.dspx"));
            QVERIFY2(dspxConverter.save(originalProject, &source, error), qPrintable(error));
            QVERIFY(QFile::copy(originalProject, relocatedProject));
            QVERIFY(QFile::rename(originalAudio, relocatedAudio));
            QVERIFY(!QFileInfo::exists(originalAudio));
            audioProjects.append(relocatedProject);
            audioPaths.append(relocatedAudio);
        }
    }
    const auto before = runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto initialTrackCount = context->m_appModel->tracks().size();
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    QVERIFY(fileGuard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, fileGuard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    QJsonArray items;
    const QStringList paths = relativeAudio   ? audioProjects
                              : cancelRunning ? QStringList{midi, dspx}
                                              : QStringList{dspx, midi};
    for (int index = 0; index < paths.size(); ++index) {
        QJsonObject item{
            {QStringLiteral("path"), paths[index]}
        };
        if (keepDocumentTempo)
            item.insert(QStringLiteral("options"),
                        QJsonObject{{QStringLiteral("import_tempo"), false}});
        const bool valid = index == 0 ? invalidItems < 2 : invalidItems == 0;
        if (valid) {
            const auto plan =
                registry.invoke(QStringLiteral("formats.inspect"),
                                {
                                    {QStringLiteral("path"),    paths[index]            },
                                    {QStringLiteral("purpose"), QStringLiteral("import")}
            });
            QVERIFY2(plan, qPrintable(plan ? QString{} : plan.getError().message));
            const auto digest = plan.get().value(QStringLiteral("plan_digest")).toString();
            QVERIFY(!digest.isEmpty());
            item.insert(QStringLiteral("plan_digest"), digest);
        }
        items.append(item);
    }
    const QJsonObject arguments{
        {QStringLiteral("document_id"),       before.documentId.toString()        },
        {QStringLiteral("expected_revision"), static_cast<qint64>(before.revision)},
        {QStringLiteral("failure_policy"),
         bestEffort ? QStringLiteral("best_effort") : QStringLiteral("atomic")    },
        {QStringLiteral("items"),             items                               }
    };
    const auto idFromResult = [](const QJsonObject &result) {
        return Automation::TaskId::fromString(result.value(QStringLiteral("task_id")).toString());
    };
    if (invalidItems == 0 && changeAfterAdmission.isEmpty()) {
        auto previewArguments = arguments;
        previewArguments.insert(QStringLiteral("validate_only"), true);
        const auto tasksBefore = runtime().automationTasks().list(before.documentId);
        const auto preview =
            registry.invoke(QStringLiteral("documents.import_batch"), previewArguments);
        QVERIFY2(preview, qPrintable(preview ? QString{} : preview.getError().message));
        QVERIFY(preview.get().value(QStringLiteral("validated_only")).toBool());
        QCOMPARE(runtime().automationTasks().list(before.documentId), tasksBefore);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        const auto pending = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
        QVERIFY2(pending, qPrintable(pending ? QString{} : pending.getError().message));
        const auto pendingId = idFromResult(pending.get());
        QVERIFY(runtime().tasks().cancelTask(commandContext(), pendingId));
        QTRY_COMPARE(runtime().tasks().getTask(before.documentId, pendingId).get().state,
                     Automation::AutomationTaskState::Canceled);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    }
    const auto tasksBeforeAdmission = runtime().automationTasks().list(before.documentId);
    const auto *undoBeforeAdmission = historyManager->nextUndoEntry();
    ProjectParsePause parsePause(cancelRunning);
    const auto accepted = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
    if ((!bestEffort && (sourceVariant == QStringLiteral("extension") ||
                         sourceVariant == QStringLiteral("missing"))) ||
        (invalidItems == 2 && sourceVariant == QStringLiteral("missing"))) {
        QVERIFY(!accepted);
        QCOMPARE(accepted.getError().code, sourceVariant == QStringLiteral("extension")
                                               ? Automation::AutomationErrorCode::FormatUnsupported
                                               : Automation::AutomationErrorCode::FileNotFound);
        QCOMPARE(runtime().automationTasks().list(before.documentId), tasksBeforeAdmission);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(historyManager->nextUndoEntry(), undoBeforeAdmission);
        if (bestEffort) {
            QVERIFY2(dspxConverter.save(dspx, context->m_appModel, error), qPrintable(error));
            QVERIFY2(midiConverter.save(midi, context->m_appModel, error), qPrintable(error));
            const auto retry = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
            QVERIFY2(retry, qPrintable(retry ? QString{} : retry.getError().message));
            const auto retryId = idFromResult(retry.get());
            QVERIFY(!retryId.isNull());
            const auto retryTask = [&] {
                return runtime().tasks().getTask(before.documentId, retryId);
            };
            QTRY_VERIFY_WITH_TIMEOUT(
                retryTask() &&
                    (retryTask().get().state == Automation::AutomationTaskState::Succeeded ||
                     retryTask().get().state == Automation::AutomationTaskState::Failed),
                10000);
            const auto completed = retryTask().get();
            QVERIFY2(completed.state == Automation::AutomationTaskState::Succeeded,
                     qPrintable(completed.error ? completed.error->message : QString{}));
            QVERIFY(context->m_appModel->tracks().size() > initialTrackCount);
            QCOMPARE(runtime().documentVersion().revision, before.revision + 1);
            QVERIFY(runtime().history().undo(commandContext()));
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
            QCOMPARE(historyManager->nextUndoEntry(), undoBeforeAdmission);
        }
        return;
    }
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    auto id = idFromResult(accepted.get());
    QVERIFY(!id.isNull());
    if (cancelRunning) {
        QTRY_COMPARE(parsePause.entered.available(), 1);
        QVERIFY(parsePause.worker);
        const auto canceled =
            registry.invoke(QStringLiteral("tasks.cancel"),
                            {
                                {QStringLiteral("scope"),       QStringLiteral("document")  },
                                {QStringLiteral("document_id"), before.documentId.toString()},
                                {QStringLiteral("task_id"),     id.toString()               }
        });
        QVERIFY2(canceled, qPrintable(canceled ? QString{} : canceled.getError().message));
        QTRY_COMPARE(runtime().tasks().getTask(before.documentId, id).get().state,
                     Automation::AutomationTaskState::Canceled);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QCOMPARE(historyManager->nextUndoEntry(), undoBeforeAdmission);
        parsePause.resume();
        QTRY_VERIFY(!parsePause.worker);
        QCOMPARE(runtime().documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        const auto retried = registry.invoke(QStringLiteral("documents.import_batch"), arguments);
        QVERIFY2(retried, qPrintable(retried ? QString{} : retried.getError().message));
        const auto canceledId = id;
        id = idFromResult(retried.get());
        QVERIFY(!id.isNull() && id != canceledId);
    } else if (changeAfterAdmission == QStringLiteral("source")) {
        QFile changed(midi);
        QVERIFY(changed.open(QIODevice::Append));
        QCOMPARE(changed.write("changed after inspection"), qint64(24));
    } else if (changeAfterAdmission == QStringLiteral("document")) {
        QVERIFY(runtime().project().renameTrack(
            commandContext(), Automation::TrackId(context->m_appModel->tracks().first()->id()),
            QStringLiteral("Edited while importing")));
    }
    const auto expectedVersion = runtime().documentVersion();
    const auto expectedModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *expectedUndo = historyManager->nextUndoEntry();
    const auto task = [&] { return runtime().tasks().getTask(before.documentId, id); };
    QTRY_VERIFY_WITH_TIMEOUT(
        task() && (task().get().state == Automation::AutomationTaskState::Succeeded ||
                   task().get().state == Automation::AutomationTaskState::Failed),
        10000);
    if (invalidItems == 2 ||
        ((invalidItems > 0 || (!changeAfterAdmission.isEmpty() && !cancelRunning)) &&
         !bestEffort)) {
        QCOMPARE(task().get().state, Automation::AutomationTaskState::Failed);
        if (changeAfterAdmission == QStringLiteral("source")) {
            QVERIFY(task().get().error);
            QCOMPARE(task().get().error->code, Automation::AutomationErrorCode::InvalidArgument);
            QCOMPARE(task().get().error->fieldPath, QStringLiteral("items.plan_digest"));
        } else if (changeAfterAdmission == QStringLiteral("document")) {
            QVERIFY(task().get().error);
            QCOMPARE(task().get().error->code, Automation::AutomationErrorCode::RevisionConflict);
        }
        QCOMPARE(runtime().documentVersion(), expectedVersion);
        QCOMPARE(context->m_appModel->tracks().size(), initialTrackCount);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), expectedModel);
        QCOMPARE(historyManager->nextUndoEntry(), expectedUndo);
    } else {
        const auto terminal = task().get();
        QVERIFY2(terminal.state == Automation::AutomationTaskState::Succeeded,
                 qPrintable(terminal.error ? terminal.error->message : QString{}));
        QVERIFY(context->m_appModel->tracks().size() > initialTrackCount);
        QVERIFY(terminal.mutation);
        QCOMPARE(terminal.mutation->warnings.isEmpty(),
                 invalidItems == 0 && sourceVariant != QStringLiteral("empty") &&
                     (changeAfterAdmission.isEmpty() || cancelRunning));
        if (sourceVariant == QStringLiteral("empty")) {
            QCOMPARE(terminal.mutation->warnings.size(), 1);
            QVERIFY(terminal.mutation->warnings.first().contains(QStringLiteral("No tracks")));
        }
        if (changeAfterAdmission == QStringLiteral("source") ||
            sourceVariant == QStringLiteral("empty"))
            QCOMPARE(context->m_appModel->tracks().size(), initialTrackCount * 2);
        QCOMPARE(runtime().documentVersion().revision, before.revision + 1);
        const auto verifyImportedAudio = [&] {
            for (int index = 0; index < audioPaths.size(); ++index) {
                QPointer<AudioClip> imported;
                for (auto *track : context->m_appModel->tracks()) {
                    if (track->name() != QStringLiteral("Audio source %1").arg(index))
                        continue;
                    for (auto *clip : track->clips()) {
                        if (auto *audio = qobject_cast<AudioClip *>(clip))
                            imported = audio;
                    }
                }
                QVERIFY(imported);
                QTRY_VERIFY_WITH_TIMEOUT(
                    imported && imported->audioInfo().frames == 48000 * (index + 1), 10000);
                QCOMPARE(QFileInfo(imported->path()).canonicalFilePath(),
                         QFileInfo(audioPaths[index]).canonicalFilePath());
                // With the document map the first 120 ticks consume 250 ms, then the tempo
                // doubles. Otherwise the first source contributes a uniform 120 BPM map.
                QCOMPARE(imported->start() + imported->clipStart(), 480);
                QCOMPARE(imported->trimStartMs(), index == 0 ? 250.0 : 500.0);
                QCOMPARE(imported->playLengthMs(), index == 0 ? 500.0 : 1000.0);
                const int expectedTicks = keepDocumentTempo ? (index == 0 ? 360 : 840)
                                                            : (index == 0 ? 480 : 960);
                QCOMPARE(imported->clipLen(), expectedTicks);
            }
            QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        };
        if (relativeAudio)
            verifyImportedAudio();
        QVERIFY(runtime().history().undo(commandContext()));
        QCOMPARE(context->m_appModel->tracks().size(), initialTrackCount);
        QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Target"));
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        if (relativeAudio) {
            QVERIFY(runtime().history().redo(commandContext()));
            verifyImportedAudio();
        }
    }
}

void ApplicationWorkflowTests::publicSaveChecksTheCurrentPathBeforeReplacingTheDocument_data() {
    QTest::addColumn<QString>("requestedName");
    QTest::addColumn<QString>("extensionPolicy");
    QTest::newRow("append-missing-extension")
        << QStringLiteral("current") << QStringLiteral("append_if_missing");
    QTest::newRow("replace-other-extension")
        << QStringLiteral("current.data") << QStringLiteral("replace");
}

void ApplicationWorkflowTests::publicSaveChecksTheCurrentPathBeforeReplacingTheDocument() {
    QFETCH(QString, requestedName);
    QFETCH(QString, extensionPolicy);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto incomingDirectory = files.filePath(QStringLiteral("incoming"));
    QVERIFY(QDir().mkpath(incomingDirectory));
    const auto currentPath = files.filePath(QStringLiteral("current.dspx"));
    const auto requestedPath = files.filePath(requestedName);
    const QByteArray originalFile("Existing unrelated file");
    {
        QFile untouched(requestedPath);
        QVERIFY(untouched.open(QIODevice::WriteOnly));
        QCOMPARE(untouched.write(originalFile), qint64(originalFile.size()));
    }
    const auto incomingPath = QDir(incomingDirectory).filePath(QStringLiteral("replacement.dspx"));
    AppModel replacement;
    replacement.setTimeline(context->m_appModel->timeline());
    auto *replacementTrack = new Track;
    replacementTrack->setName(QStringLiteral("Replacement"));
    QVERIFY(replacement.appendTrack(replacementTrack));
    DspxProjectConverter converter;
    QString error;
    QVERIFY2(converter.save(incomingPath, &replacement, error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto currentTrack = Automation::TrackId(context->m_appModel->tracks().first()->id());
    QVERIFY(
        runtime().project().renameTrack(commandContext(), currentTrack, QStringLiteral("Draft")));
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard guard;
    Automation::AdmissionController admission;
    QVERIFY(guard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, guard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    const auto saveArguments = [&] {
        const auto version = runtime().documentVersion();
        return QJsonObject{
            {"document_id",       version.documentId.toString()        },
            {"expected_revision", static_cast<qint64>(version.revision)}
        };
    };
    const auto originalVersion = runtime().documentVersion();
    const auto missingPath = registry.invoke(QStringLiteral("documents.save"), saveArguments());
    QVERIFY(!missingPath);
    QCOMPARE(missingPath.getError().code, Automation::AutomationErrorCode::PathRequired);
    QCOMPARE(runtime().documentVersion(), originalVersion);
    auto saveAs = saveArguments();
    saveAs.insert(QStringLiteral("path"), requestedPath);
    saveAs.insert(QStringLiteral("extension_policy"), extensionPolicy);
    saveAs.insert(QStringLiteral("overwrite_policy"), QStringLiteral("reject"));
    auto validationArguments = saveAs;
    validationArguments.insert(QStringLiteral("validate_only"), true);
    const auto validated =
        registry.invoke(QStringLiteral("documents.save_as"), validationArguments);
    QVERIFY2(validated, qPrintable(validated ? QString{} : validated.getError().message));
    QVERIFY(!QFileInfo::exists(currentPath));
    QCOMPARE(runtime().documentVersion(), originalVersion);
    const auto stillUnnamed = runtime().documents().getDocument(originalVersion.documentId);
    QVERIFY(stillUnnamed);
    QVERIFY(stillUnnamed.get().path.isEmpty());
    QVERIFY(!historyManager->isOnSavePoint());
    const auto savedAs = registry.invoke(QStringLiteral("documents.save_as"), saveAs);
    QVERIFY2(savedAs, qPrintable(savedAs ? QString{} : savedAs.getError().message));
    QVERIFY(historyManager->isOnSavePoint());
    const auto named = runtime().documents().getDocument(runtime().documentVersion().documentId);
    QVERIFY(named);
    QCOMPARE(QFileInfo(named.get().path).canonicalFilePath(),
             QFileInfo(currentPath).canonicalFilePath());
    {
        QFile untouched(requestedPath);
        QVERIFY(untouched.open(QIODevice::ReadOnly));
        QCOMPARE(untouched.readAll(), originalFile);
    }
    QVERIFY(runtime().project().renameTrack(commandContext(), currentTrack,
                                            QStringLiteral("Unsaved edit")));
    QVERIFY(!historyManager->isOnSavePoint());
    const auto dirtyVersion = runtime().documentVersion();
    const auto dirtyModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undo = historyManager->nextUndoEntry();
    const auto open = [&] {
        const auto version = runtime().documentVersion();
        return registry.invoke(QStringLiteral("documents.open"),
                               {
                                   {"current_document_id", version.documentId.toString()        },
                                   {"expected_revision",   static_cast<qint64>(version.revision)},
                                   {"path",                incomingPath                         },
                                   {"discard_changes",     false                                }
        });
    };
    const auto dirtyOpen = open();
    QVERIFY(!dirtyOpen);
    QVERIFY2(dirtyOpen.getError().code == Automation::AutomationErrorCode::InvalidArgument,
             qPrintable(dirtyOpen.getError().message + QStringLiteral(" at ") +
                        dirtyOpen.getError().fieldPath));
    QCOMPARE(dirtyOpen.getError().fieldPath, QStringLiteral("discard_changes"));
    QVERIFY(guard.setConfiguredRoots({incomingDirectory}));
    const auto denied = registry.invoke(QStringLiteral("documents.save"), saveArguments());
    QVERIFY(!denied);
    QCOMPARE(denied.getError().code, Automation::AutomationErrorCode::PermissionDenied);
    QCOMPARE(runtime().documentVersion(), dirtyVersion);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), dirtyModel);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    {
        AppModel persisted;
        QVERIFY2(converter.load(currentPath, &persisted, error, ImportMode::NewProject),
                 qPrintable(error));
        QCOMPARE(persisted.tracks().first()->name(), QStringLiteral("Draft"));
    }
    QVERIFY(guard.setConfiguredRoots({files.path()}));
    const auto saved = registry.invoke(QStringLiteral("documents.save"), saveArguments());
    QVERIFY2(saved, qPrintable(saved ? QString{} : saved.getError().message));
    QVERIFY(historyManager->isOnSavePoint());
    QCOMPARE(runtime().documentVersion(), dirtyVersion);
    QCOMPARE(historyManager->nextUndoEntry(), undo);
    {
        AppModel persisted;
        QVERIFY2(converter.load(currentPath, &persisted, error, ImportMode::NewProject),
                 qPrintable(error));
        QCOMPARE(persisted.tracks().first()->name(), QStringLiteral("Unsaved edit"));
    }
    const auto accepted = open();
    QVERIFY2(accepted, qPrintable(accepted ? QString{} : accepted.getError().message));
    const auto taskId = Automation::TaskId::fromString(accepted.get().value("task_id").toString());
    QVERIFY(!taskId.isNull());
    const auto completed = [&] {
        const auto task = runtime().tasks().getTask(runtime().documentVersion().documentId, taskId);
        return task && (task.get().state == Automation::AutomationTaskState::Succeeded ||
                        task.get().state == Automation::AutomationTaskState::Failed ||
                        task.get().state == Automation::AutomationTaskState::Canceled);
    };
    QTRY_VERIFY_WITH_TIMEOUT(completed(), 10000);
    const auto task = runtime().tasks().getTask(runtime().documentVersion().documentId, taskId);
    QVERIFY(task);
    QVERIFY2(task.get().state == Automation::AutomationTaskState::Succeeded,
             qPrintable(task.get().error ? task.get().error->message : QString{}));
    QVERIFY(runtime().documentVersion().documentId != dirtyVersion.documentId);
    const auto status = registry.invoke(QStringLiteral("tasks.get"),
                                        {{"scope", "document"},
                                         {"document_id", dirtyVersion.documentId.toString()},
                                         {"task_id", taskId.toString()}});
    QVERIFY(status);
    QCOMPARE(status.get().value("result").toObject().value("current").toObject()
                 .value("document_id").toString(),
             runtime().documentVersion().documentId.toString());
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Replacement"));
    QVERIFY(historyManager->isOnSavePoint());
    QVERIFY(!historyManager->canUndo());
}

void ApplicationWorkflowTests::publicProjectLoadChecksPlansAndParserFailures_data() {
    QTest::addColumn<QString>("sourceFormat");
    QTest::addColumn<bool>("opening");
    QTest::addColumn<QByteArray>("changeAfterAdmission");
    QTest::addColumn<bool>("corruptSource");
    QTest::newRow("import-native-dspx") << QStringLiteral("dspx") << false << QByteArray() << false;
    QTest::newRow("import-external-libresvip")
        << QStringLiteral("libresvip") << false << QByteArray() << false;
    QTest::newRow("open-native-dspx") << QStringLiteral("dspx") << true << QByteArray() << false;
    QTest::newRow("open-relocated-audio-reference")
        << QStringLiteral("dspx-relocated-audio") << true << QByteArray() << false;
    QTest::newRow("import-relocated-audio-reference")
        << QStringLiteral("dspx-relocated-audio") << false << QByteArray() << false;
    QTest::newRow("open-external-libresvip")
        << QStringLiteral("libresvip") << true << QByteArray() << false;
    QTest::newRow("import-midi") << QStringLiteral("midi") << false << QByteArray() << false;
    QTest::newRow("open-midi") << QStringLiteral("midi") << true << QByteArray() << false;
    QTest::newRow("cancel-queued-open")
        << QStringLiteral("dspx") << true << QByteArray("cancel") << false;
    QTest::newRow("cancel-running-open")
        << QStringLiteral("dspx") << true << QByteArray("cancel-running") << false;
    QTest::newRow("cancel-running-import")
        << QStringLiteral("dspx") << false << QByteArray("cancel-running") << false;
    QTest::newRow("revoke-import-access")
        << QStringLiteral("dspx") << false << QByteArray("revoke") << false;
    QTest::newRow("replace-import-source")
        << QStringLiteral("dspx") << false << QByteArray("replace-source") << false;
    QTest::newRow("edit-while-opening")
        << QStringLiteral("dspx") << true << QByteArray("edit-document") << false;
    QTest::newRow("converter-fails-after-admission")
        << QStringLiteral("libresvip") << false << QByteArray("converter-error") << false;
    QTest::newRow("corrupt-native-open-and-retry")
        << QStringLiteral("dspx") << true << QByteArray() << true;
    QTest::newRow("corrupt-midi-import-and-retry")
        << QStringLiteral("midi") << false << QByteArray() << true;
}

void ApplicationWorkflowTests::publicProjectLoadChecksPlansAndParserFailures() {
    QFETCH(QString, sourceFormat);
    QFETCH(bool, opening);
    QFETCH(QByteArray, changeAfterAdmission);
    QFETCH(bool, corruptSource);
    const bool relativeAudio = sourceFormat == QStringLiteral("dspx-relocated-audio");
    const bool externalConverter = sourceFormat == QStringLiteral("libresvip");
    const bool midi = sourceFormat == QStringLiteral("midi");
    const auto oldExecutable = context->m_appOptions->general()->libreSVIPPath;
    const auto oldResult = qgetenv("DSEL_TEST_LIBRESVIP_RESULT");
    const auto restoreConverter = qScopeGuard([&] {
        context->m_appOptions->general()->libreSVIPPath = oldExecutable;
        if (oldResult.isNull())
            qunsetenv("DSEL_TEST_LIBRESVIP_RESULT");
        else
            qputenv("DSEL_TEST_LIBRESVIP_RESULT", oldResult);
    });
    if (externalConverter) {
        context->m_appOptions->general()->libreSVIPPath = QCoreApplication::applicationFilePath();
        qputenv("DSEL_TEST_LIBRESVIP_RESULT", "success");
    }
    QTemporaryDir files;
    QVERIFY(files.isValid());
    AppModel source;
    source.setTimeline(Timeline(
        {
            {0, 87.0}
    },
        {{0, 6, 8}}));
    auto *sourceTrack = new Track;
    sourceTrack->setName(QStringLiteral("Imported lead"));
    auto *sourceClip = new SingingClip;
    sourceClip->setStart(1920);
    sourceClip->setLength(1920);
    sourceClip->setClipLen(1920);
    auto *sourceNote = new Note(sourceClip);
    sourceNote->setLocalStart(240);
    sourceNote->setLength(120);
    sourceNote->setKeyIndex(72);
    sourceNote->setLyric(QStringLiteral("你好"));
    sourceNote->setLanguage(QStringLiteral("cmn"));
    sourceClip->insertNote(sourceNote);
    sourceTrack->insertClip(sourceClip);
    QString originalAudioPath;
    QString relocatedAudioPath;
    if (relativeAudio) {
        QVERIFY(QDir().mkpath(files.filePath(QStringLiteral("original/media"))));
        QVERIFY(QDir().mkpath(files.filePath(QStringLiteral("relocated/media"))));
        originalAudioPath = files.filePath(QStringLiteral("original/media/reference.wav"));
        relocatedAudioPath = files.filePath(QStringLiteral("relocated/media/reference.wav"));
        QVERIFY(TestSupport::writeWave(originalAudioPath, QVector<float>(4800, 0.125f)));
        auto *audio = new AudioClip;
        audio->setName(QStringLiteral("Imported accompaniment"));
        audio->setStart(5760);
        audio->setLength(120);
        audio->setClipLen(120);
        audio->setPath(originalAudioPath);
        sourceTrack->insertClip(audio);
    }
    QVERIFY(source.appendTrack(sourceTrack));
    auto path = files.filePath(midi                ? QStringLiteral("待导入.mid")
                               : externalConverter ? QStringLiteral("待导入 project.svp")
                               : relativeAudio     ? QStringLiteral("original/待导入.dspx")
                                                   : QStringLiteral("待导入.dspx"));
    std::unique_ptr<IProjectConverter> converter;
    if (midi)
        converter = std::make_unique<MidiConverter>();
    else
        converter = std::make_unique<DspxProjectConverter>();
    QString error;
    QVERIFY2(converter->save(path, &source, error), qPrintable(error));
    if (relativeAudio) {
        const auto relocatedProject = files.filePath(QStringLiteral("relocated/待导入.dspx"));
        QVERIFY(QFile::copy(path, relocatedProject));
        QVERIFY(QFile::rename(originalAudioPath, relocatedAudioPath));
        QVERIFY(!QFileInfo::exists(originalAudioPath));
        path = relocatedProject;
    }
    const auto retainFailedInput = qScopeGuard([&] {
        if (QTest::currentTestFailed())
            files.setAutoRemove(false);
    });
    const auto releaseAudio = qScopeGuard([&] {
        if (!relativeAudio)
            return;
        QVERIFY(runtime().documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    });
    if (corruptSource) {
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(broken.write("invalid project input"), qint64(21));
    }
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime().documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto originalTracks = context->m_appModel->tracks();
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    QVERIFY(fileGuard.setConfiguredRoots({files.path()}));
    Automation::PublicAutomationRegistry registry(
        runtime(), access, fileGuard, admission,
        Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                       &SynthrtEngine::instance()));
    QString digest;
    if (!corruptSource) {
        const auto inspected =
            registry.invoke(QStringLiteral("formats.inspect"),
                            {
                                {QStringLiteral("path"),    path                            },
                                {QStringLiteral("purpose"),
                                 opening ? QStringLiteral("open") : QStringLiteral("import")}
        });
        QVERIFY2(inspected, qPrintable(inspected ? QString() : inspected.getError().message));
        digest = inspected.get().value(QStringLiteral("plan_digest")).toString();
        QVERIFY(!digest.isEmpty());
    }
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QJsonObject arguments{
        {opening ? QStringLiteral("current_document_id") : QStringLiteral("document_id"),
         before.documentId.toString()                                                                                         },
        {QStringLiteral("expected_revision"),                                             static_cast<qint64>(before.revision)},
        {QStringLiteral("path"),                                                          path                                },
        {QStringLiteral("options"),                                                       QJsonObject{}                       }
    };
    if (!digest.isEmpty())
        arguments.insert(QStringLiteral("plan_digest"), digest);
    if (opening)
        arguments.insert(QStringLiteral("discard_changes"), true);
    const bool cancelRunning = changeAfterAdmission == "cancel-running";
    ProjectParsePause parsePause(cancelRunning);
    const auto load = [&] {
        return registry.invoke(opening ? QStringLiteral("documents.open")
                                       : QStringLiteral("documents.import"),
                               arguments,
                               {.clientId = QStringLiteral("project-import-client"),
                                .source = Automation::InvocationSource::PublicJsonRpc});
    };
    if (sourceFormat == QStringLiteral("dspx") && !corruptSource &&
        changeAfterAdmission.isEmpty()) {
        const auto tasksBefore = runtime().automationTasks().size();
        const auto *undoBefore = historyManager->nextUndoEntry();
        const auto savedBefore = historyManager->isOnSavePoint();
        const auto operation =
            opening ? QStringLiteral("documents.open") : QStringLiteral("documents.import");
        const auto verifyRejected = [&](const QJsonObject &request,
                                        Automation::AutomationErrorCode code) {
            const auto rejected =
                registry.invoke(operation, request,
                                {.clientId = QStringLiteral("project-import-client"),
                                 .source = Automation::InvocationSource::PublicJsonRpc});
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code, code);
            QCOMPARE(rejected.getError().operationId, operation);
            QCOMPARE(runtime().automationTasks().size(), tasksBefore);
            QCOMPARE(runtime().documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
            QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
            QCOMPARE(historyManager->isOnSavePoint(), savedBefore);
        };
        auto stale = arguments;
        stale.insert(opening ? QStringLiteral("current_document_id")
                             : QStringLiteral("document_id"),
                     QUuid::createUuid().toString(QUuid::WithoutBraces));
        verifyRejected(stale, Automation::AutomationErrorCode::DocumentChanged);
        stale = arguments;
        stale.insert(QStringLiteral("expected_revision"), static_cast<qint64>(before.revision + 1));
        verifyRejected(stale, Automation::AutomationErrorCode::RevisionConflict);
        const auto unsupportedPath = files.filePath(QStringLiteral("unsupported.project-format"));
        QVERIFY(QFile::copy(path, unsupportedPath));
        auto unsupported = arguments;
        unsupported.insert(QStringLiteral("path"), unsupportedPath);
        unsupported.remove(QStringLiteral("plan_digest"));
        verifyRejected(unsupported, Automation::AutomationErrorCode::FormatUnsupported);
    }
    const auto accepted = load();
    QVERIFY2(accepted, qPrintable(accepted ? QString() : accepted.getError().message));
    auto id =
        Automation::TaskId::fromString(accepted.get().value(QStringLiteral("task_id")).toString());
    QVERIFY(!id.isNull());
    if (cancelRunning) {
        QTRY_COMPARE(parsePause.entered.available(), 1);
        QVERIFY(parsePause.worker);
        const auto canceled =
            registry.invoke(QStringLiteral("tasks.cancel"),
                            {
                                {QStringLiteral("scope"),       QStringLiteral("document")  },
                                {QStringLiteral("document_id"), before.documentId.toString()},
                                {QStringLiteral("task_id"),     id.toString()               }
        },
                            {.clientId = QStringLiteral("project-import-client"),
                             .source = Automation::InvocationSource::PublicJsonRpc});
        QVERIFY2(canceled, qPrintable(canceled ? QString{} : canceled.getError().message));
    } else if (changeAfterAdmission == "cancel") {
        QVERIFY(runtime().tasks().cancelTask(commandContext(), id));
    } else if (changeAfterAdmission == "revoke") {
        QVERIFY(fileGuard.setConfiguredRoots({}));
    } else if (changeAfterAdmission == "replace-source") {
        sourceTrack->setName(QStringLiteral("Different source after admission"));
        QVERIFY2(converter->save(path, &source, error), qPrintable(error));
    } else if (changeAfterAdmission == "edit-document") {
        QVERIFY(runtime().project().renameTrack(commandContext(),
                                                Automation::TrackId(originalTracks.first()->id()),
                                                QStringLiteral("Edit while opening")));
    } else if (changeAfterAdmission == "converter-error") {
        qputenv("DSEL_TEST_LIBRESVIP_RESULT", "error");
    }
    const auto expectedRetainedVersion = runtime().documentVersion();
    const auto expectedRetainedModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto expectedRetainedSavePoint = historyManager->isOnSavePoint();
    const auto task = [&] {
        return runtime().tasks().getTask(runtime().documentVersion().documentId, id);
    };
    QTRY_VERIFY_WITH_TIMEOUT(
        task() && (task().get().state == Automation::AutomationTaskState::Succeeded ||
                   task().get().state == Automation::AutomationTaskState::Failed ||
                   task().get().state == Automation::AutomationTaskState::Canceled),
        10000);
    auto terminal = task().get();
    if (corruptSource || !changeAfterAdmission.isEmpty()) {
        QCOMPARE(terminal.state, changeAfterAdmission.startsWith("cancel")
                                     ? Automation::AutomationTaskState::Canceled
                                     : Automation::AutomationTaskState::Failed);
        if (terminal.state == Automation::AutomationTaskState::Failed)
            QVERIFY(terminal.error && !terminal.error->message.isEmpty());
        QCOMPARE(runtime().documentVersion(), expectedRetainedVersion);
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), expectedRetainedModel);
        QCOMPARE(historyManager->canUndo(), changeAfterAdmission == "edit-document");
        QCOMPARE(historyManager->isOnSavePoint(), expectedRetainedSavePoint);
        if (cancelRunning) {
            parsePause.resume();
            QTRY_VERIFY(!parsePause.worker);
            QCOMPARE(runtime().documentVersion(), expectedRetainedVersion);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), expectedRetainedModel);
        }
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        if (!corruptSource && changeAfterAdmission != "converter-error" && !cancelRunning)
            return;
        if (corruptSource) {
            QVERIFY2(converter->save(path, &source, error), qPrintable(error));
        } else if (!cancelRunning) {
            QVERIFY(
                terminal.error->message.contains(QStringLiteral("Fixture conversion rejected")));
            qputenv("DSEL_TEST_LIBRESVIP_RESULT", "success");
        }
        const auto retried = load();
        QVERIFY2(retried, qPrintable(retried ? QString{} : retried.getError().message));
        const auto failedId = id;
        id = Automation::TaskId::fromString(
            retried.get().value(QStringLiteral("task_id")).toString());
        QVERIFY(!id.isNull() && id != failedId);
        QTRY_VERIFY_WITH_TIMEOUT(
            task() && task().get().state == Automation::AutomationTaskState::Succeeded, 10000);
        terminal = task().get();
    }
    QVERIFY2(terminal.state == Automation::AutomationTaskState::Succeeded,
             qPrintable(terminal.error ? terminal.error->message : QString()));
    const auto tracks = context->m_appModel->tracks();
    if (opening) {
        QVERIFY(runtime().documentVersion().documentId != before.documentId);
        QCOMPARE(tracks.size(), 1);
        if (midi) {
            QVERIFY(qAbs(context->m_appModel->timeline().tempos().first().value - 87.0) < 0.001);
            QCOMPARE(context->m_appModel->timeline().timeSignatures(),
                     source.timeline().timeSignatures());
        } else {
            QCOMPARE(context->m_appModel->timeline(), source.timeline());
        }
        const auto document =
            runtime().documents().getDocument(runtime().documentVersion().documentId);
        QVERIFY(document);
        if (externalConverter || midi) {
            QVERIFY(document.get().path.isEmpty());
            QCOMPARE(document.get().projectName, QFileInfo(path).completeBaseName());
        } else
            QCOMPARE(QFileInfo(document.get().path).canonicalFilePath(),
                     QFileInfo(path).canonicalFilePath());
        QCOMPARE(historyManager->isOnSavePoint(), !externalConverter && !midi);
        QVERIFY(!historyManager->canUndo());
    } else {
        QCOMPARE(runtime().documentVersion().documentId, before.documentId);
        QCOMPARE(tracks.size(), originalTracks.size() + 1);
        for (int index = 0; index < originalTracks.size(); ++index)
            QCOMPARE(tracks.at(index), originalTracks.at(index));
    }
    const auto *importedTrack = tracks.last();
    QCOMPARE(importedTrack->name(), sourceTrack->name());
    QCOMPARE(importedTrack->clips().count(), sourceTrack->clips().count());
    const auto *importedClip = qobject_cast<SingingClip *>(*importedTrack->clips().begin());
    QVERIFY(importedClip);
    if (!midi)
        QCOMPARE(importedClip->start(), sourceClip->start());
    QCOMPARE(importedClip->notes().count(), 1);
    const auto *importedNote = *importedClip->notes().begin();
    QCOMPARE(importedClip->start() + importedNote->localStart(),
             sourceClip->start() + sourceNote->localStart());
    QCOMPARE(importedNote->length(), sourceNote->length());
    QCOMPARE(importedNote->keyIndex(), sourceNote->keyIndex());
    QCOMPARE(importedNote->lyric(), sourceNote->lyric());
    if (relativeAudio) {
        QPointer<AudioClip> importedAudio;
        for (auto *candidate : importedTrack->clips()) {
            if (auto *audio = qobject_cast<AudioClip *>(candidate))
                importedAudio = audio;
        }
        QVERIFY(importedAudio);
        QTRY_VERIFY_WITH_TIMEOUT(importedAudio && importedAudio->audioInfo().frames == 4800, 10000);
        QCOMPARE(QFileInfo(importedAudio->path()).canonicalFilePath(),
                 QFileInfo(relocatedAudioPath).canonicalFilePath());
    }
    if (midi && !opening && !corruptSource) {
        QVERIFY(!originalTracks.isEmpty());
        const auto exportVersion = runtime().documentVersion();
        const auto exportModel = TestSupport::projectSnapshot(*context->m_appModel);
        const auto *exportUndo = historyManager->nextUndoEntry();
        const QList<const Track *> selectedTracks{importedTrack, originalTracks.first()};
        for (qsizetype index = 0; index < selectedTracks.size(); ++index) {
            const auto *selectedTrack = selectedTracks.at(index);
            QVERIFY(selectedTrack && selectedTrack->clips().count() == 1);
            const auto *selectedClip = qobject_cast<SingingClip *>(*selectedTrack->clips().begin());
            QVERIFY(selectedClip && selectedClip->notes().count() == 1);
            const auto *selectedNote = *selectedClip->notes().begin();
            const auto exportPath =
                files.filePath(QStringLiteral("selected-track-%1.mid").arg(index));
            const auto exported = registry.invoke(
                QStringLiteral("exports.midi.start"),
                QJsonObject{
                    {QStringLiteral("document_id"),      exportVersion.documentId.toString()    },
                    {QStringLiteral("path"),             exportPath                             },
                    {QStringLiteral("overwrite_policy"), QStringLiteral("reject")               },
                    {QStringLiteral("options"),
                     QJsonObject{{QStringLiteral("track_ids"), QJsonArray{selectedTrack->id()}}}},
            });
            QVERIFY2(exported, qPrintable(exported ? QString{}
                                                   : QStringLiteral("%1: %2").arg(
                                                         exported.getError().fieldPath,
                                                         exported.getError().message)));
            const auto exportId = Automation::TaskId::fromString(
                exported.get().value(QStringLiteral("task_id")).toString());
            QVERIFY(!exportId.isNull());
            const auto exportTask = [&] {
                return runtime().tasks().getTask(exportVersion.documentId, exportId);
            };
            QTRY_VERIFY_WITH_TIMEOUT(
                exportTask() &&
                    (exportTask().get().state == Automation::AutomationTaskState::Succeeded ||
                     exportTask().get().state == Automation::AutomationTaskState::Failed),
                10000);
            const auto exportResult = exportTask().get();
            QVERIFY2(exportResult.state == Automation::AutomationTaskState::Succeeded,
                     qPrintable(exportResult.error ? exportResult.error->message : QString{}));
            const auto parsed = MidiFileParser::parse(exportPath);
            QVERIFY2(parsed.valid, qPrintable(parsed.errorMessage));
            qsizetype noteCount = 0;
            for (const auto &track : parsed.mediate.tracks()) {
                for (const auto &note : track.notes) {
                    ++noteCount;
                    QCOMPARE(QString::fromStdString(track.title), selectedTrack->name());
                    QCOMPARE(note.noteOnTick, selectedClip->start() + selectedNote->localStart());
                    QCOMPARE(note.length, selectedNote->length());
                    QCOMPARE(note.key, selectedNote->keyIndex());
                    QCOMPARE(QString::fromStdString(note.lyric), selectedNote->lyric());
                }
            }
            QCOMPARE(noteCount, qsizetype{1});
            QCOMPARE(runtime().documentVersion(), exportVersion);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), exportModel);
            QCOMPARE(historyManager->nextUndoEntry(), exportUndo);
        }
    }
    if (!opening) {
        QVERIFY(runtime().history().undo(commandContext()));
        QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
        QVERIFY(!historyManager->canUndo());
    }
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
}

void ApplicationWorkflowTests::libreSvipProcessFailuresLeaveTheDocumentUntouched_data() {
    QTest::addColumn<QByteArray>("result");
    QTest::newRow("converter-not-configured") << QByteArray("unconfigured");
    QTest::newRow("converter-cannot-start") << QByteArray("missing-executable");
    QTest::newRow("converter-rejects-source") << QByteArray("error");
    QTest::newRow("converter-omits-output") << QByteArray("missing");
    QTest::newRow("converter-writes-empty-output") << QByteArray("empty");
}

void ApplicationWorkflowTests::libreSvipProcessFailuresLeaveTheDocumentUntouched() {
    QFETCH(QByteArray, result);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto inputPath = files.filePath(QStringLiteral("source.svp"));
    QFile input(inputPath);
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write("fixture input"), 13);
    input.close();
    const auto oldExecutable = context->m_appOptions->general()->libreSVIPPath;
    const auto oldResult = qgetenv("DSEL_TEST_LIBRESVIP_RESULT");
    const auto restoreConverter = qScopeGuard([&] {
        context->m_appOptions->general()->libreSVIPPath = oldExecutable;
        if (oldResult.isNull())
            qunsetenv("DSEL_TEST_LIBRESVIP_RESULT");
        else
            qputenv("DSEL_TEST_LIBRESVIP_RESULT", oldResult);
    });
    context->m_appOptions->general()->libreSVIPPath = QCoreApplication::applicationFilePath();
    qputenv("DSEL_TEST_LIBRESVIP_RESULT", result);
    const auto before = runtime().documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    if (result == "unconfigured" || result == "missing-executable") {
        const auto executable = result == "unconfigured"
                                    ? QString()
                                    : files.filePath(QStringLiteral("missing-converter"));
        const auto failed = LibreSVIPConverter::convertToDspx(executable, inputPath);
        QVERIFY(!failed.success());
        QVERIFY(!failed.errorMessage.isEmpty());
    } else {
        const auto services = Automation::createFileAutomationServices();
        const auto failed = services.convertLibreSvipToDspx(inputPath);
        QVERIFY(!failed);
        QCOMPARE(failed.getError().code, Automation::AutomationErrorCode::FormatUnsupported);
        QVERIFY(!failed.getError().message.isEmpty());
        if (result == "error")
            QVERIFY(
                failed.getError().message.contains(QStringLiteral("Fixture conversion rejected")));
    }
    if (result == "error") {
        Automation::PublicDocumentBatchImportRequest request;
        request.command = commandContext();
        request.items = {
            {.canonicalPath = inputPath, .formatId = QStringLiteral("libresvip")}
        };
        const auto host = Automation::createPublicAutomationHostServices(
            runtime(), context->m_appModel, &SynthrtEngine::instance());
        const auto accepted = host.importDocuments(request);
        QVERIFY2(accepted, qPrintable(accepted ? QString() : accepted.getError().message));
        const auto task = [&] {
            return runtime().tasks().getTask(before.documentId, accepted.get().taskId);
        };
        QTRY_VERIFY_WITH_TIMEOUT(
            task() && task().get().state == Automation::AutomationTaskState::Failed, 10000);
        QVERIFY(task().get().error);
        QVERIFY(
            task().get().error->message.contains(QStringLiteral("Fixture conversion rejected")));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    }
    if (result == "unconfigured") {
        Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
        Automation::AutomationFileGuard guard;
        Automation::AdmissionController admission;
        QVERIFY(guard.setConfiguredRoots({files.path()}));
        Automation::PublicAutomationRegistry registry(
            runtime(), access, guard, admission,
            Automation::createPublicAutomationHostServices(runtime(), context->m_appModel,
                                                           &SynthrtEngine::instance()));
        const QJsonObject arguments{
            {QStringLiteral("path"),    inputPath             },
            {QStringLiteral("purpose"), QStringLiteral("open")}
        };
        const auto *beforeUndo = historyManager->nextUndoEntry();
        {
            const auto searchPath = qgetenv("PATH");
            const auto restoreSearchPath = qScopeGuard([&] {
                if (searchPath.isNull())
                    qunsetenv("PATH");
                else
                    qputenv("PATH", searchPath);
            });
            context->m_appOptions->general()->libreSVIPPath = QString{};
            qputenv("PATH", files.path().toLocal8Bit());
            QVERIFY(LibreSVIPFormatHandler::executablePath().isEmpty());
            const auto rejected = registry.invoke(QStringLiteral("formats.inspect"), arguments);
            QVERIFY(!rejected);
            QCOMPARE(rejected.getError().code,
                     Automation::AutomationErrorCode::HostCapabilityUnavailable);
            QCOMPARE(rejected.getError().fieldPath, QStringLiteral("format_id"));
            QVERIFY(rejected.getError().message.contains(QStringLiteral("libresvip-cli")));
            QCOMPARE(runtime().documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
            QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
        }
        context->m_appOptions->general()->libreSVIPPath = QCoreApplication::applicationFilePath();
        qputenv("DSEL_TEST_LIBRESVIP_RESULT", "success");
        DspxProjectConverter converter;
        QString error;
        QVERIFY2(converter.save(inputPath, context->m_appModel, error), qPrintable(error));
        const auto recovered = registry.invoke(QStringLiteral("formats.inspect"), arguments);
        QVERIFY2(recovered, qPrintable(recovered ? QString{} : recovered.getError().message));
        QVERIFY(!recovered.get().value(QStringLiteral("plan_digest")).toString().isEmpty());
        QCOMPARE(historyManager->nextUndoEntry(), beforeUndo);
    }
    QCOMPARE(runtime().documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
}
