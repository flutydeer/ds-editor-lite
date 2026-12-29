#include "tst_application_gui.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/FileWriteBlocker.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Bootstrap/AppEnvironment.h"
#include "Bootstrap/StartupArguments.h"
#include "Bootstrap/SingleInstanceCoordinator.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Options/Pages/FileDataPage.h"
#include "Modules/Inference/ExecutionProvider.h"
#include "Modules/AutoRecover/AutoRecoverScheduler.h"
#include "Modules/AutoRecover/AutoRecoverScanTask.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"
#include "Modules/AutoRecover/AutoRecoverWriteTask.h"
#include "UI/Dialogs/Options/Pages/DeveloperPage.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Recovery/DocumentRecoveryDialog.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/MainWindow.h"

#include <lite/History/HistoryManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Support/JsonUtils.h>
#include <lite/Tasking/TaskManager.h>

#include <QGuiApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QPointer>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSemaphore>
#include <QThreadPool>
#include <QTimer>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest/QTest>

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

using TestSupport::openOptionsPage;

void ApplicationGuiTests::cacheCleanupRequiresConfirmationAndRefreshesThePage() {
    QTRY_COMPARE(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir cacheDirectory;
    QVERIFY(cacheDirectory.isValid());
    const auto originalDirectory = appOptions->inference()->cacheDirectory;
    const auto restore =
        qScopeGuard([&] { appOptions->inference()->cacheDirectory = originalDirectory; });
    appOptions->inference()->cacheDirectory = cacheDirectory.path();
    const auto cachePath = cacheDirectory.filePath(
        QStringLiteral("infer-duration-output-%1.json").arg(QString(40, QLatin1Char('a'))));
    const auto otherPath = cacheDirectory.filePath(QStringLiteral("user-note.txt"));
    for (const auto &path : {cachePath, otherPath}) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("test data"), qint64(9));
    }

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::FileData);
    if (QTest::currentTestFailed())
        return;
    auto *clean = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceCleanCache"));
    auto *refresh = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceScanCache"));
    auto *stats = TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("inferenceCacheStats"));
    QVERIFY(clean);
    QVERIFY(refresh);
    QVERIFY(stats);
    QTRY_VERIFY(clean->isEnabled());
    QVERIFY(refresh->isEnabled());
    const auto scannedText = stats->property("text").toString();
    QVERIFY(!scannedText.isEmpty());
    const auto respondToConfirmation = [&](const bool accept) {
        bool responded = false;
        const TestSupport::ModalDialogResponse<MessageDialog> respond([&](MessageDialog &dialog) {
            QVERIFY(QGuiApplication::modalWindow() == &dialog);
            QVERIFY(dialog.transientParent() == &panel);
            const auto label = FileDataPage::tr(accept ? "Clean Up" : "Cancel");
            responded = TestSupport::clickDialogButton(dialog, label);
            QVERIFY(responded);
        });
        TestSupport::clickSetting(panel, clean);
        QVERIFY(responded);
    };

    respondToConfirmation(false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFileInfo::exists(cachePath));
    QVERIFY(QFileInfo::exists(otherPath));
    QCOMPARE(stats->property("text").toString(), scannedText);
    QVERIFY(clean->isEnabled());

    respondToConfirmation(true);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(refresh->isEnabled());
    QVERIFY(!QFileInfo::exists(cachePath));
    QCOMPARE(stats->property("text").toString(), FileDataPage::tr("No cache files"));
    QVERIFY(!clean->isEnabled());
    QVERIFY(QFileInfo::exists(otherPath));
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::disablingRecoveryConfirmsHiddenAndNewBackups() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings && settings.get().general.autoRecoveryEnabled);
    QVERIFY(AutoRecover::storedBackupIds().isEmpty());
    AutoRecover::BackupMetadata future;
    future.backupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    future.schema = AutoRecover::kMetadataSchema + 1;
    future.writtenAt = QDateTime::currentDateTime();
    AutoRecover::BackupMetadata later;
    later.backupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    later.writtenAt = QDateTime::currentDateTime();
    const auto cleanup = qScopeGuard([&] {
        AutoRecover::removeBackup(future.backupId);
        AutoRecover::removeBackup(later.backupId);
        QVERIFY(runtime.settings().updateGeneral({}, settings.get().general));
    });
    const auto content = QJsonDocument(TestSupport::projectSnapshot(*context->m_appModel)).toJson();
    QString error;
    QVERIFY2(AutoRecover::writeBackup(future, content, &error), qPrintable(error));

    AppOptionsDialog panel;
    openOptionsPage(panel, AppOptionsGlobal::FileData);
    if (QTest::currentTestFailed())
        return;
    auto *toggle =
        TestSupport::settingsItem(panel.bodyItem(), QStringLiteral("generalAutoRecovery"));
    QVERIFY(toggle && toggle->property("checked").toBool());
    const auto prompt = [&] { return TestSupport::visibleDialogForWindow<MessageDialog>(panel); };
    TestSupport::clickSetting(panel, toggle);
    QTRY_VERIFY(prompt());
    QVERIFY(prompt()->message().contains(QStringLiteral("1")));
    QVERIFY(TestSupport::clickDialogButton(*prompt(), MessageDialog::tr("Cancel")));
    QTRY_VERIFY(!prompt());
    QVERIFY(toggle->property("checked").toBool());
    QVERIFY(appOptions->general()->autoRecoveryEnabled);
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(future.backupId)));

    TestSupport::clickSetting(panel, toggle);
    QTRY_VERIFY(prompt());
    // A different document finishes a snapshot after the user has seen the first warning.
    QVERIFY2(AutoRecover::writeBackup(later, content, &error), qPrintable(error));
    const auto disable = FileDataPage::tr("Disable and Delete");
    QVERIFY(TestSupport::clickDialogButton(*prompt(), disable));
    QTRY_VERIFY(prompt() && prompt()->message().contains(QStringLiteral("2")));
    QVERIFY(appOptions->general()->autoRecoveryEnabled);
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(future.backupId)));
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(later.backupId)));

    QVERIFY(TestSupport::clickDialogButton(*prompt(), disable));
    QTRY_VERIFY(!prompt() && !appOptions->general()->autoRecoveryEnabled);
    QVERIFY(!toggle->property("checked").toBool());
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(future.backupId)));
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(later.backupId)));
}

void ApplicationGuiTests::recoveryRetriesKeepOneUnpublishedSnapshotAndTheLastGoodCopy() {
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    QVERIFY(AutoRecover::ensureDirectory());
    const auto unrelatedId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cleanup = qScopeGuard([&] {
        scheduler->setTimings(30000, 300000, 1000);
        scheduler->discardBackup();
        AutoRecover::removeBackup(unrelatedId);
    });
    QFile unrelated(AutoRecover::contentPath(unrelatedId));
    QVERIFY(unrelated.open(QIODevice::WriteOnly));
    const auto content = QJsonDocument(TestSupport::projectSnapshot(*context->m_appModel)).toJson();
    QCOMPARE(unrelated.write(content), content.size());
    unrelated.close();

    QSignalSpy published(scheduler, &AutoRecoverScheduler::backupWritten);
    int failures = 0;
    QObject observations;
    connect(taskManager, &TaskManager::taskChanged, &observations,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                auto *write = dynamic_cast<AutoRecoverWriteTask *>(task);
                if (!write || published.size() != 1)
                    return;
                const auto marker = AutoRecover::metadataPath(write->backupId());
                if (change == TaskManager::Added) {
                    if (failures == 2) {
                        scheduler->setTimings(30000, 300000, 1000);
                        return;
                    }
                    // A directory blocks just the commit marker while the DSPX can be written.
                    QVERIFY(QDir().mkdir(marker));
                } else if (!write->success()) {
                    QVERIFY(QDir().rmdir(marker));
                    ++failures;
                    const auto committed = published.first().first().toString();
                    const auto ready = AutoRecover::pendingBackups();
                    QCOMPARE(ready.size(), 1);
                    QCOMPARE(ready.first().backupId, committed);
                    QCOMPARE(AutoRecover::storedBackupIds(),
                             (QSet<QString>{unrelatedId, committed, write->backupId()}));
                }
            });
    scheduler->setTimings(20, 20, 5);
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Work during a metadata write failure");
    QVERIFY(context->m_coreRuntime->project().insertTrack(commandContext(), 0, track));
    QTRY_VERIFY_WITH_TIMEOUT(published.size() >= 2, 5000);
    QCOMPARE(failures, 2);
    const auto replacement = published.last().first().toString();
    QCOMPARE(AutoRecover::storedBackupIds(), (QSet<QString>{unrelatedId, replacement}));
    const auto ready = AutoRecover::pendingBackups();
    QCOMPARE(ready.size(), 1);
    QCOMPARE(ready.first().backupId, replacement);

    historyManager->undo();
    QCOMPARE(AutoRecover::storedBackupIds(), QSet<QString>{unrelatedId});
    QVERIFY(unrelated.open(QIODevice::ReadOnly));
    QCOMPARE(unrelated.readAll(), content);
}

namespace {
    void createRecoveryFixture(const QString &id, const QString &path) {
        DspxProjectConverter converter;
        AppModel model;
        QString error;
        QVERIFY2(converter.save(path, &model, error), qPrintable(error));
        auto *track = new Track;
        track->setName(QStringLiteral("Recovered track"));
        QVERIFY(model.appendTrack(track));
        QByteArray content;
        QVERIFY2(converter.serializeProject(path, &model, content, error), qPrintable(error));
        AutoRecover::BackupMetadata metadata;
        metadata.backupId = id;
        metadata.originalPath = path;
        metadata.projectName = QFileInfo(path).fileName();
        metadata.writtenAt = QDateTime::currentDateTime();
        metadata.setBaseline(FileSystem::FileVersion::read(path));
        QVERIFY2(AutoRecover::writeBackup(metadata, content, &error), qPrintable(error));
    }
}

void ApplicationGuiTests::recoveryWaitsForAllWindowsAfterStartupReplacement_data() {
    QTest::addColumn<bool>("exportLast");
    QTest::newRow("modal-last") << false;
    QTest::newRow("export-last") << true;
}

void ApplicationGuiTests::recoveryWaitsForAllWindowsAfterStartupReplacement() {
    QFETCH(bool, exportLast);
    QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cleanup = qScopeGuard([&] { AutoRecover::removeBackup(id); });
    createRecoveryFixture(id, files.filePath(QStringLiteral("recover.dspx")));
    if (QTest::currentTestFailed())
        return;
    const auto path = files.filePath(QStringLiteral("startup.dspx"));
    DspxProjectConverter converter;
    AppModel source;
    QString error;
    QVERIFY2(converter.save(path, &source, error), qPrintable(error));
    DocumentWindowManager windows(*context);
    auto &primary = windows.createDocument();
    auto &other = windows.createDocument();
    auto &runtime = *other.context->m_coreRuntime;
    const auto before = context->m_coreRuntime->documentVersion();
    const auto dialog = [&] {
        return TestSupport::visibleDialogForWindow<DocumentRecoveryDialog>(
            *windows.active()->window);
    };
    QObject observer;
    int scans = 0;
    connect(taskManager, &TaskManager::taskChanged, &observer,
            [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                if (change == TaskManager::Added && dynamic_cast<AutoRecoverScanTask *>(task))
                    ++scans;
            });
    std::optional<WindowDialogs::DialogExecution> modal;
    modal.emplace(&runtime);
    runtime.setModelUseDepth(Automation::DocumentModelUse::AudioExport, 1);
    const auto release = qScopeGuard(
        [&] { runtime.setModelUseDepth(Automation::DocumentModelUse::AudioExport, 0); });
    windows.open({path}, &primary);
    windows.offerRecoveredDocuments();
    QTRY_VERIFY_WITH_TIMEOUT(
        context->m_coreRuntime->documentVersion().documentId != before.documentId &&
            primary.openingPath.isEmpty() && !documentWorkflowController->busy(),
        10000);
    if (exportLast)
        modal.reset();
    else
        runtime.setModelUseDepth(Automation::DocumentModelUse::AudioExport, 0);
    QCoreApplication::sendPostedEvents(&windows, QEvent::MetaCall);
    QVERIFY(runtime.documentBusy(runtime.documentVersion().documentId));
    QCOMPARE(scans, 0);
    modal.reset();
    runtime.setModelUseDepth(Automation::DocumentModelUse::AudioExport, 0);
    QTRY_VERIFY_WITH_TIMEOUT(dialog(), 10000);
    QCOMPARE(dialog()->selectedCandidates().size(), 1);
    QCOMPARE(dialog()->selectedCandidates().first().metadata.backupId, id);
    dialog()->reject();
    QCoreApplication::sendPostedEvents(&windows, QEvent::MetaCall);
    QCOMPARE(scans, 1);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
}

void ApplicationGuiTests::recoveredDocumentKeepsItsBackupUntilHandover_data() {
    QTest::addColumn<QString>("handover");
    QTest::newRow("save") << QStringLiteral("save");
    QTest::newRow("discard") << QStringLiteral("discard");
    QTest::newRow("snapshot-after-failure") << QStringLiteral("snapshot");
}

void ApplicationGuiTests::recoveredDocumentKeepsItsBackupUntilHandover() {
    QFETCH(QString, handover);
    QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("original.dspx"));
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    const auto cleanup = qScopeGuard([&] {
        scheduler->setTimings(30000, 300000, 1000);
        scheduler->discardBackup();
        AutoRecover::removeBackup(id);
    });
    createRecoveryFixture(id, path);
    if (QTest::currentTestFailed())
        return;
    DocumentWindowManager windows(*context);
    auto &host = windows.createDocument();
    auto &runtime = *context->m_coreRuntime;
    windows.offerRecoveredDocuments();
    const auto dialog = [&] {
        return TestSupport::visibleDialogForWindow<DocumentRecoveryDialog>(*host.window);
    };
    QTRY_VERIFY(dialog());
    QCOMPARE(dialog()->selectedCandidates().size(), 1);

    QObject observations;
    bool failed = false;
    QSignalSpy published(scheduler, &AutoRecoverScheduler::backupWritten);
    if (handover == QStringLiteral("snapshot")) {
        scheduler->setTimings(20, 300000, 5);
        connect(taskManager, &TaskManager::taskChanged, &observations,
                [&](TaskManager::TaskChangeType change, Task *task, qsizetype) {
                    auto *write = dynamic_cast<AutoRecoverWriteTask *>(task);
                    if (!write || failed)
                        return;
                    const auto marker = AutoRecover::metadataPath(write->backupId());
                    if (change == TaskManager::Added) {
                        QVERIFY(QDir().mkdir(marker));
                    } else {
                        QVERIFY(!write->success());
                        QVERIFY(QDir().rmdir(marker));
                        failed = true;
                        const auto ready = AutoRecover::pendingBackups();
                        QCOMPARE(ready.size(), 1);
                        QCOMPARE(ready.first().backupId, id);
                    }
                });
    }
    dialog()->accept();
    QTRY_VERIFY(!documentWorkflowController->busy() && runtime.documentPath() == path);
    QVERIFY(!historyManager->isOnSavePoint());
    QCOMPARE(context->m_appModel->tracks().size(), 1);
    QCOMPARE(context->m_appModel->tracks().first()->name(), QStringLiteral("Recovered track"));
    if (handover == QStringLiteral("snapshot")) {
        QTRY_VERIFY_WITH_TIMEOUT(!published.isEmpty(), 5000);
        QVERIFY(failed);
        const auto replacement = AutoRecover::pendingBackups();
        QCOMPARE(replacement.size(), 1);
        QCOMPARE(replacement.first().backupId, published.first().first().toString());
    } else {
        // A second crash here would still offer the original copy.
        const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
        QCOMPARE(report.candidates.size(), 1);
        QCOMPARE(report.candidates.first().metadata.backupId, id);
        if (handover == QStringLiteral("save"))
            QVERIFY(runtime.documents().saveDocument(commandContext(), path));
        else
            QVERIFY(windows.close(host, TerminationSavePolicy::Discard));
    }
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(id)));
    QVERIFY(!QFileInfo::exists(AutoRecover::metadataPath(id)));
}

void ApplicationGuiTests::recoveryDetachesWhenAnotherWindowClaimsTheFile() {
    QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("owned.dspx"));
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto cleanup = qScopeGuard([&] { AutoRecover::removeBackup(id); });
    createRecoveryFixture(id, path);
    if (QTest::currentTestFailed())
        return;
    DocumentWindowManager windows(*context);
    auto &owner = windows.createDocument();
    windows.offerRecoveredDocuments();
    const auto dialog = [&] {
        return TestSupport::visibleDialogForWindow<DocumentRecoveryDialog>(*owner.window);
    };
    QTRY_VERIFY(dialog());
    const QPointer<DocumentRecoveryDialog> prompt(dialog());
    const auto selected = prompt->selectedCandidates();
    QCOMPARE(selected.size(), 1);
    QCOMPARE(selected.first().restorePath, path);
    // The scan originally found the path free. An open request now has it reserved.
    windows.open({path}, &owner);
    QCOMPARE(windows.findPath(path), &owner);
    QVERIFY(prompt);
    prompt->accept();
    QTRY_COMPARE(windows.documents().size(), 2u);
    const auto &other = *windows.documents().back();
    QTRY_COMPARE(owner.context->m_coreRuntime->documentPath(), path);
    const SingletonRegistry::Scope scope(other.context->services());
    auto &recovered = *other.context->m_coreRuntime;
    QTRY_VERIFY(!documentWorkflowController->busy() && !historyManager->isOnSavePoint());
    QCOMPARE(other.context->m_appModel->tracks().size(), 1);
    QCOMPARE(other.context->m_appModel->tracks().first()->name(),
             QStringLiteral("Recovered track"));
    QVERIFY(recovered.documentPath().isEmpty());
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(id)));
    const auto confirmed = FileSystem::FileVersion::read(path);
    const auto rejected = recovered.documents().saveDocumentAs(
        {.expected = recovered.documentVersion()}, path, true, confirmed);
    QVERIFY(!rejected);
    QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
    QVERIFY(confirmed.matches(FileSystem::FileVersion::read(path)));
    QVERIFY(!historyManager->isOnSavePoint());
}

void ApplicationGuiTests::delayedRecoveryOnlyOffersPreviousSessions() {
    QTRY_COMPARE(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready);
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("editing.dspx"));
    const auto oldId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    const auto cleanup = qScopeGuard([&] {
        scheduler->setTimings(30000, 300000, 1000);
        scheduler->discardBackup();
        AutoRecover::removeBackup(oldId);
    });
    createRecoveryFixture(oldId, path);
    if (QTest::currentTestFailed())
        return;
    DocumentWindowManager windows(*context);
    auto &owner = windows.createDocument();
    windows.open({path}, &owner);
    auto &runtime = *context->m_coreRuntime;
    QTRY_VERIFY(!documentWorkflowController->busy() && runtime.documentPath() == path);
    scheduler->setTimings(20, 300000, 5);
    QSignalSpy published(scheduler, &AutoRecoverScheduler::backupWritten);
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Current edits");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    QTRY_VERIFY_WITH_TIMEOUT(!published.isEmpty(), 5000);
    const auto liveId = published.first().first().toString();
    QCOMPARE(AutoRecover::storedBackupIds(), (QSet<QString>{oldId, liveId}));

    windows.offerRecoveredDocuments();
    const auto dialog = [&] {
        return TestSupport::visibleDialogForWindow<DocumentRecoveryDialog>(*owner.window);
    };
    QTRY_VERIFY(dialog());
    const auto candidates = dialog()->candidates();
    QCOMPARE(candidates.size(), 1);
    QCOMPARE(candidates.first().metadata.backupId, oldId);
    QVERIFY(candidates.first().restorePath.isEmpty());
    dialog()->reject();
    QTRY_VERIFY(!dialog());
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(liveId)));
    QVERIFY(windows.close(owner, TerminationSavePolicy::Discard));
    QCOMPARE(AutoRecover::storedBackupIds(), QSet<QString>{oldId});
}

void ApplicationGuiTests::enablingRecoveryProtectsUnsavedWork() {
    auto &runtime = *context->m_coreRuntime;
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    auto general = settings.get().general;
    const auto restoreOptions = qScopeGuard(
        [&] { QVERIFY(runtime.settings().updateGeneral({}, settings.get().general)); });
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    // Snapshots have to happen inside the test instead of thirty seconds later.
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings = qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    general.autoRecoveryEnabled = false;
    QVERIFY(runtime.settings().updateGeneral({}, general));

    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Unsaved work");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, track));
    QVERIFY(!historyManager->isOnSavePoint());
    // Nothing may be written while the option is off, even with the short test timings.
    QTest::qWait(200);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());

    // Switching the option back on has to protect the work that is already unsaved.
    general.autoRecoveryEnabled = true;
    QVERIFY(runtime.settings().updateGeneral({}, general));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
}

// Returning to the save point must not adopt changes another program made to the project file: the
// baseline belongs to the last load or save, so a later crash still detaches from that file.

void ApplicationGuiTests::undoToSavePointKeepsTheSavedFileBaseline() {
    auto &runtime = *context->m_coreRuntime;
    auto *scheduler = context->autoRecover();
    QVERIFY(scheduler);
    scheduler->setTimings(20, 20, 5);
    const auto restoreTimings =
        qScopeGuard([scheduler] { scheduler->setTimings(30000, 300000, 1000); });

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto projectPath = directory.filePath(QStringLiteral("Baseline.dspx"));
    QVERIFY(runtime.documents().saveDocument(commandContext(), projectPath));
    QVERIFY(historyManager->isOnSavePoint());
    const auto savedSize = QFileInfo(projectPath).size();
    QVERIFY(savedSize > 0);

    Automation::TrackDraftDto firstEdit;
    firstEdit.name = QStringLiteral("First edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, firstEdit));
    QVERIFY(!historyManager->isOnSavePoint());

    // Another program rewrites the project file while this document stays open.
    {
        QFile file(projectPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QByteArrayLiteral("{}")) == 2);
    }
    QVERIFY(QFileInfo(projectPath).size() != savedSize);

    historyManager->undo();
    QVERIFY(historyManager->isOnSavePoint());
    // The transition back to the save point is where the file used to be read again.
    QTest::qWait(100);

    Automation::TrackDraftDto secondEdit;
    secondEdit.name = QStringLiteral("Second edit");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, secondEdit));
    QTRY_VERIFY_WITH_TIMEOUT(!AutoRecover::pendingBackups().isEmpty(), 5000);
    const auto backups = AutoRecover::pendingBackups();
    const auto written = std::find_if(backups.cbegin(), backups.cend(), [&](const auto &metadata) {
        return QFileInfo(metadata.originalPath).fileName() == QFileInfo(projectPath).fileName();
    });
    QVERIFY(written != backups.cend());
    QVERIFY(written->hasBaseline);
    QCOMPARE(written->baselineSize, savedSize);
}
