#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"
#include "../TestSupport/QuickItems.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include "UI/Dialogs/ResourceCheck/AudioResourcePage.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "Utils/UiLanguageManager.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WaveFixture.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectConverters/DspxProjectConverter.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QStyleHints>
#include <QWindow>
#include <QtTest/QTest>

namespace {
    void enterResourceText(QLineEdit *editor, const QString &text) {
        QVERIFY(editor);
        QTest::mouseClick(editor, Qt::LeftButton);
        QTRY_VERIFY(editor->hasFocus());
        QTest::keySequence(editor, QKeySequence::SelectAll);
        if (text.isEmpty()) {
            QTest::keyClick(editor, Qt::Key_Backspace);
        } else {
            QApplication::clipboard()->setText(text);
            QTest::keySequence(editor, QKeySequence::Paste);
        }
        QCOMPARE(editor->text(), text);
    }

    void clickPackageControl(QQuickWindow &window, QQuickItem *item) {
        QVERIFY(item && item->isVisible() && item->isEnabled() && !item->size().isEmpty());
        const auto point = TestSupport::quickCenter(item);
        QTest::mouseMove(&window, point);
        QTest::mouseClick(&window, Qt::LeftButton, {}, point);
    }

    void filterPackageList(QQuickWindow &window, QQuickItem *search, const QString &text) {
        clickPackageControl(window, search);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(search->hasActiveFocus());
        QApplication::clipboard()->setText(text);
        QTest::keySequence(&window, QKeySequence::SelectAll);
        QTest::keySequence(&window, QKeySequence::Paste);
        QCOMPARE(search->property("text").toString(), text);
    }

    QQuickItem *audioResourceItem(const ResourceCheckDialog &dialog, const QString &name) {
        return TestSupport::findQuickItem(dialog.formItem(), [&name](const QQuickItem *item) {
            return item->objectName() == name;
        });
    }

    QString audioResourceCell(const AudioResourcePage &page, int row, int column) {
        return page.data(page.index(row, column)).toString();
    }

    void clickAudioResourceItem(QQuickItem &item) {
        QVERIFY(item.window() && item.isVisible() && item.isEnabled());
        QTest::mouseClick(item.window(), Qt::LeftButton, {}, TestSupport::quickCenter(&item));
    }
}

void ApplicationGuiTests::pitchSourceSelectionReturnsOnlyAcceptedAudio_data() {
    QTest::addColumn<QString>("completion");
    QTest::newRow("accept-selected-source") << QStringLiteral("accept");
    QTest::newRow("cancel-selected-source") << QStringLiteral("cancel");
    QTest::newRow("escape-selected-source") << QStringLiteral("escape");
    QTest::newRow("close-selected-source") << QStringLiteral("close");
}

void ApplicationGuiTests::pitchSourceSelectionReturnsOnlyAcceptedAudio() {
    QFETCH(QString, completion);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    AudioClip first;
    first.setName(QStringLiteral("First source"));
    first.setPath(files.filePath(QStringLiteral("first.wav")));
    AudioClip second;
    second.setName(QStringLiteral("Second source"));
    second.setPath(files.filePath(QStringLiteral("second.wav")));
    QVERIFY(TestSupport::writeWave(first.path(), QVector<float>(4800, 0.125f)));
    QVERIFY(TestSupport::writeWave(second.path(), QVector<float>(9600, 0.25f)));
    const auto before = context->m_coreRuntime->documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto *undoBefore = historyManager->nextUndoEntry();

    ExtractPitchParamDialog dialog({&first, &second});
    dialog.show();
    dialog.requestActivate();
    auto *form = dialog.formItem();
    QVERIFY(form);
    QTRY_VERIFY(dialog.isActive());
    QVERIFY(!dialog.okEnabled());
    QCOMPARE(dialog.selectedClipId, -1);
    QTest::keyClick(&dialog, Qt::Key_Return);
    QVERIFY(dialog.isVisible());
    QQuickItem *target = nullptr;
    QTRY_VERIFY(target = TestSupport::findQuickItem(form, [&](QQuickItem *item) {
        return item->property("modelData").toString().contains(second.path());
    }));
    QTest::mouseClick(&dialog, Qt::LeftButton, {},
                      target->mapToScene(QPointF(16, target->height() / 2)).toPoint());
    QCOMPARE(dialog.selectedClipId, second.id());
    QVERIFY(dialog.okEnabled());
    if (completion == QStringLiteral("accept")) {
        QTest::keyClick(&dialog, Qt::Key_F);
        QTest::keyClick(&dialog, Qt::Key_I);
        QTest::keyClick(&dialog, Qt::Key_R);
        QCOMPARE(dialog.selectedClipId, first.id());
        QTest::keyClick(&dialog, Qt::Key_End);
        QCOMPARE(dialog.selectedClipId, second.id());
    }
    if (completion == QStringLiteral("accept")) {
        QVERIFY(TestSupport::clickDialogButton(dialog, OKCancelDialog::tr("&OK").remove(u'&')));
    } else if (completion == QStringLiteral("cancel")) {
        QVERIFY(TestSupport::clickDialogButton(dialog, OKCancelDialog::tr("&Cancel").remove(u'&')));
    } else if (completion == QStringLiteral("escape")) {
        QTest::keyClick(&dialog, Qt::Key_Escape);
    } else {
        QVERIFY(dialog.close());
    }
    QVERIFY(!dialog.isVisible());
    const bool accepted = completion == QStringLiteral("accept");
    QCOMPARE(dialog.result(), accepted ? QuickFormDialog::Accepted : QuickFormDialog::Rejected);
    QCOMPARE(dialog.selectedClipId, accepted ? second.id() : -1);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
}

void ApplicationGuiTests::packageSearchShowsTheSelectedPackageDetails() {
    QTRY_VERIFY_WITH_TIMEOUT(
        appStatus->inferEngineEnvStatus.get() == AppStatus::ModuleStatus::Ready &&
            appStatus->packageModuleStatus.get() == AppStatus::ModuleStatus::Ready,
        15000);
    PackageInfo selectedPackage;
    const auto packages = packageManager->installedPackages().successfulPackages;
    for (const auto &package : packages) {
        for (const auto &singer : package.singers()) {
            if (singer.singerId() == TestSupport::fixtureSingerId())
                selectedPackage = package;
        }
    }
    QVERIFY(!selectedPackage.isEmpty());
    const auto before = context->m_coreRuntime->documentVersion();
    PackageManagerDialog dialog;
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isExposed() && dialog.isActive());
    const auto control = [&](const char *name) {
        return TestSupport::findQuickItem(dialog.formItem(), [name](const QQuickItem *item) {
            return item->objectName() == QLatin1StringView(name);
        });
    };
    auto *search = control("packageSearch");
    auto *list = control("packageList");
    auto *placeholder = control("packageDetailsPlaceholder");
    auto *details = control("packageDetails");
    auto *packageId = control("packageId");
    auto *vendor = control("packageVendor");
    auto *version = control("packageVersion");
    auto *description = control("packageDescription");
    auto *readme = control("packageReadme");
    auto *scroll = control("packageDetailsScroll");
    auto *website = control("openPackageWebsite");
    auto *verify = control("verifyPackage");
    QVERIFY(search && list);
    QVERIFY(placeholder);
    QVERIFY(details);
    QVERIFY(packageId);
    QVERIFY(vendor);
    QVERIFY(version);
    QVERIFY(description && readme && scroll && website);
    QVERIFY(verify);
    QVERIFY(placeholder->isVisible());

    auto *grip = control("packagePaneGrip");
    QVERIFY(grip);
    const auto visibleGrip = [&] {
        const QRect localGrip =
            grip->mapRectToScene(grip->boundingRect()).toAlignedRect()
                .intersected(QRect(QPoint(), dialog.size()));
        return QRect(dialog.mapToGlobal(localGrip.topLeft()), localGrip.size())
            .intersected(dialog.screen()->availableGeometry());
    };
    QTRY_VERIFY(grip->isVisible() && !visibleGrip().isEmpty());
    const auto globalStart = visibleGrip().center();
    const auto dragStart = dialog.mapFromGlobal(globalStart);
    const auto dragEnd = dragStart + QPoint(65, 0);
    QVERIFY(dialog.screen()->availableGeometry().contains(dialog.mapToGlobal(dragEnd)));
    const auto initialListWidth = list->width();
    {
        QTest::mouseMove(&dialog, dragStart);
        QTest::mousePress(&dialog, Qt::LeftButton, {}, dragStart);
        const auto release = qScopeGuard([&] {
            QTest::mouseRelease(&dialog, Qt::LeftButton, {}, dragEnd);
        });
        QTest::mouseMove(&dialog, dragEnd);
        QTRY_VERIFY(list->width() > initialListWidth);
    }
    QVERIFY(list->width() > initialListWidth);

    filterPackageList(dialog, search, selectedPackage.id().toUpper());
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(list->property("count").toInt(), 1);
    QQuickItem *row = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), 0) && row);
    clickPackageControl(dialog, row);
    QVERIFY(details->isVisible());
    QVERIFY(!placeholder->isVisible());
    QCOMPARE(packageId->property("text").toString(), selectedPackage.id());
    QCOMPARE(vendor->property("text").toString(),
             selectedPackage.displayVendor(UiLanguageManager::currentBcp47Candidates()));
    QCOMPARE(version->property("text").toString(),
             QStringLiteral("v") + selectedPackage.version().toString());
    const auto expectedDescription =
        selectedPackage.displayDescription(UiLanguageManager::currentBcp47Candidates());
    QCOMPARE(description->property("text").toString(),
             expectedDescription.isEmpty()
                 ? QCoreApplication::translate("DescriptionCard", "No description.")
                 : expectedDescription);
    if (selectedPackage.readme().isEmpty())
        QCOMPARE(readme->property("text").toString(),
                 QCoreApplication::translate("ReadMeCard", "No readme file."));
    QCOMPARE(website->isVisible(), !selectedPackage.url().isEmpty());
    QVERIFY(description->isVisible() && readme->isVisible());
    if (description->height() > scroll->height()) {
        QTest::wheelEvent(&dialog, TestSupport::quickCenter(scroll), {0, -480});
        QTRY_VERIFY(scroll->property("contentY").toReal() > 0);
    }
    QVERIFY(verify->isEnabled());
    QVERIFY(verify->isVisible());

    const auto validation =
        context->m_coreRuntime->packages().validatePackage(selectedPackage.path());
    QVERIFY(validation);
    bool verified = false;
    const TestSupport::ModalDialogResponse<MessageDialog> response([&](MessageDialog &message) {
        QCOMPARE(message.transientParent(), &dialog);
        QCOMPARE(message.modality(), Qt::WindowModal);
        QVERIFY(context->m_coreRuntime->documentBusy(before.documentId));
        auto *statusIcon = message.bodyItem()->findChild<QQuickItem *>("messageStatusIcon");
        QVERIFY(statusIcon && statusIcon->isVisible());
        QTRY_COMPARE(statusIcon->property("status").toInt(), 1);
        if (validation.get().items.isEmpty()) {
            QCOMPARE(message.statusIcon(), MessageDialog::StatusIcon::Information);
            const auto expected = PackageManagerDialog::tr("No issues found in package:\n%1")
                                      .arg(selectedPackage.path());
            QCOMPARE(message.message(), expected);
        } else {
            const bool hasErrors = validation.get().hasErrors;
            QCOMPARE(message.statusIcon(), hasErrors ? MessageDialog::StatusIcon::Critical
                                                    : MessageDialog::StatusIcon::Warning);
            const auto expected =
                hasErrors ? PackageManagerDialog::tr("Package verification failed.")
                          : PackageManagerDialog::tr("Package verification completed with warnings.");
            QCOMPARE(message.message(), expected);
            QVERIFY(TestSupport::clickDialogButton(
                message, QCoreApplication::translate("MessageDialog", "Show Details...")));
            auto *report = message.bodyItem()->findChild<QQuickItem *>("messageDetails");
            QVERIFY(report && report->isVisible());
            const auto details = report->property("text").toString();
            for (const auto &issue : validation.get().items)
                QVERIFY(details.contains(issue.message));
        }
        QVERIFY(TestSupport::clickDialogButton(message, PackageManagerDialog::tr("OK")));
        QVERIFY(!message.isVisible());
        verified = true;
    });
    clickPackageControl(dialog, verify);
    QVERIFY(verified);
    QVERIFY(!context->m_coreRuntime->documentBusy(before.documentId));
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());

    filterPackageList(dialog, search, QStringLiteral("no-such-package-for-resource-search"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(list->property("count").toInt(), 0);
    QVERIFY(placeholder->isVisible());
    QVERIFY(!details->isVisible());
    clickPackageControl(dialog, control("clearPackageSearch"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(search->property("text").toString().isEmpty());
    QVERIFY(list->property("count").toInt() > 0);
    const auto publisher =
        selectedPackage.displayVendor(UiLanguageManager::currentBcp47Candidates());
    QVERIFY(!publisher.isEmpty());
    filterPackageList(dialog, search, publisher.toUpper());
    QCOMPARE(list->property("count").toInt(), 1);
    QTest::keyClick(&dialog, Qt::Key_Tab);
    QVERIFY(list->hasActiveFocus());
    QTest::keyClick(&dialog, Qt::Key_Home);
    QCOMPARE(packageId->property("text").toString(), selectedPackage.id());

    filterPackageList(dialog, search, QStringLiteral("no-such-package-for-resource-search"));
    filterPackageList(dialog, search, selectedPackage.id());
    QVERIFY(placeholder->isVisible());
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), 0) && row);
    auto *device = QTest::createTouchDevice();
    const auto tap = TestSupport::quickCenter(row);
    QTest::touchEvent(&dialog, device).press(0, tap);
    QTest::touchEvent(&dialog, device).release(0, tap);
    QCOMPARE(packageId->property("text").toString(), selectedPackage.id());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::audioResourceConfirmationKeepsTheDecodedSource() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("located.wav"));
    const auto error = createWaveFixture(path);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    auto &runtime = *context->m_coreRuntime;
    const auto releaseAudio = qScopeGuard([&] {
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        if (QTest::currentTestFailed())
            directory.setAutoRemove(false);
    });
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto clip;
    clip.type = Automation::ClipDraftDto::Type::Audio;
    clip.properties.name = QStringLiteral("Located audio");
    clip.properties.length = 480;
    clip.properties.clipLen = 480;
    clip.audioPath = path;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Audio resource");
    track.clips = {clip};
    document.tracks = {track};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    auto *audio = qobject_cast<AudioClip *>(*appModel->tracks().first()->clips().begin());
    QVERIFY(audio);
    QTRY_VERIFY_WITH_TIMEOUT(audio->audioInfo().frames == 800 && taskManager->tasks().isEmpty(),
                             10000);
    const auto source = Automation::audioAssetSnapshotDto(*audio);
    QVERIFY(runtime.project().setAudioClipPathStatus(commandContext(),
                                                     Automation::ClipId(audio->id()), source,
                                                     AudioClip::PathStatus::Unconfirmed));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto onSavePoint = historyManager->isOnSavePoint();
    ResourceCheckDialog dialog({}, {audio->id()});
    dialog.show();
    dialog.requestActivate();
    auto *page = dialog.findChild<AudioResourcePage *>();
    QVERIFY(page && dialog.formItem() && QTest::qWaitForWindowExposed(&dialog));
    auto *table = audioResourceItem(dialog, QStringLiteral("audioResourceTable"));
    auto *confirm = audioResourceItem(dialog, QStringLiteral("audioResourceConfirm"));
    auto *relink = audioResourceItem(dialog, QStringLiteral("audioResourceRelink"));
    QVERIFY(table && confirm && relink);
    QTRY_VERIFY(dialog.isActive() && dialog.formItem()->isVisible());
    QCOMPARE(table->property("rows").toInt(), 1);
    QCOMPARE(audioResourceCell(*page, 0, 3),
             AudioResourcePage::tr("Matched by name, please confirm"));
    QVERIFY(page->hasPendingIssues());
    QVERIFY(!confirm->isEnabled() && !relink->isEnabled());
    QQuickItem *fileCell = nullptr;
    QTRY_VERIFY((fileCell = audioResourceItem(dialog, QStringLiteral("audioResourceCell0_0"))));
    clickAudioResourceItem(*fileCell);
    QVERIFY(table->hasActiveFocus());
    QCOMPARE(table->property("currentRow").toInt(), 0);
    QVERIFY(confirm->isEnabled());
    QVERIFY(relink->isEnabled());
    QVERIFY(relink->activeFocusOnTab() && confirm->activeFocusOnTab());
    {
        auto *hints = QGuiApplication::styleHints();
        const auto previousTabFocus = hints->tabFocusBehavior();
        const auto restoreTabFocus =
            qScopeGuard([&] { hints->setTabFocusBehavior(previousTabFocus); });
        // Cocoa limits Tab to text and list controls until full keyboard access is enabled.
        hints->setTabFocusBehavior(
            Qt::TabFocusBehavior(Qt::TabFocusTextControls | Qt::TabFocusListControls));
        const auto *restrictedNext = table->nextItemInFocusChain();
        QVERIFY(restrictedNext != relink && restrictedNext != confirm);
        hints->setTabFocusBehavior(Qt::TabFocusAllControls);
        QTest::keyClick(&dialog, Qt::Key_Tab);
        QVERIFY(relink->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_Tab);
        QVERIFY(confirm->hasActiveFocus());
        QTest::keyClick(&dialog, Qt::Key_Space);
    }
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
    QVERIFY(!page->hasPendingIssues());
    QVERIFY(!confirm->isEnabled() && !relink->isEnabled());
    QCOMPARE(Automation::audioAssetSnapshotDto(*audio), source);
    QCOMPARE(audio->audioInfo().frames, 800);
    QVERIFY(!audio->audioInfo().peakCache.isEmpty());
    QCOMPARE(runtime.documentVersion().documentId, before.documentId);
    QCOMPARE(historyManager->isOnSavePoint(), onSavePoint);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::missingAudioResourceRelinkCanBeCanceledAndCommitted() {
    TestSupport::MainWindowFixture host;
    host.show();
    if (QTest::currentTestFailed())
        return;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto missingPath = directory.filePath(QStringLiteral("gone/original.wav"));
    const auto replacementPath = directory.filePath(QStringLiteral("replacement.wav"));
    const auto invalidPath = directory.filePath(QStringLiteral("invalid.wav"));
    const auto error = createWaveFixture(replacementPath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    {
        QFile invalid(invalidPath);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        QVERIFY(invalid.write("invalid audio") > 0);
    }

    auto &runtime = *context->m_coreRuntime;
    const auto releaseAudio = qScopeGuard([&] {
        const auto reset = runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false));
        QTest::qVerify(bool(reset), "document reset", "release the temporary audio document",
                       __FILE__, __LINE__);
        const auto finished = QTest::qWaitFor([] { return taskManager->tasks().isEmpty(); }, 10000);
        QTest::qVerify(finished, "audio tasks finished", "release temporary audio files", __FILE__,
                       __LINE__);
        if (QTest::currentTestFailed()) {
            directory.setAutoRemove(false);
            qWarning() << "Audio resource fixture retained at" << directory.path();
        }
    });
    AppModel source;
    auto *track = new Track;
    track->setName(QStringLiteral("Audio"));
    auto *missing = new AudioClip;
    missing->setName(QStringLiteral("Missing audio"));
    missing->setLength(480);
    missing->setClipLen(480);
    missing->setPath(missingPath);
    track->insertClip(missing);
    QVERIFY(source.appendTrack(track));
    const auto projectPath = directory.filePath(QStringLiteral("missing-audio.dspx"));
    DspxProjectConverter converter;
    QString saveError;
    QVERIFY2(converter.save(projectPath, &source, saveError), qPrintable(saveError));
    documentWorkflowController->requestOpen(projectPath);
    QTRY_VERIFY(documentWorkflowController->projectPath() == projectPath &&
                !documentWorkflowController->busy());
    QCOMPARE(appModel->tracks().size(), 1);
    QCOMPARE(appModel->tracks().first()->clips().count(), 1);
    auto *audio = qobject_cast<AudioClip *>(*appModel->tracks().first()->clips().begin());
    QVERIFY(audio);
    QTRY_COMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
    QVERIFY(historyManager->isOnSavePoint());
    const auto before = runtime.documentVersion();
    const auto services = Automation::createPublicAutomationHostServices(
        runtime, context->m_appModel, context->m_synthrtEngine);
    const auto verifySourceCapabilities = [&](bool missingSource) {
        const auto version = runtime.documentVersion();
        const auto *undo = historyManager->nextUndoEntry();
        const auto queried =
            services.extractionCapabilities(version.documentId, Automation::ClipId(audio->id()));
        QVERIFY(queried);
        const auto capabilities = queried.get().toObject();
        for (const auto &kind : {QStringLiteral("pitch"), QStringLiteral("midi")}) {
            const auto capability = capabilities.value(kind).toObject();
            const auto reason = capability.value(QStringLiteral("unavailable_reason")).toString();
            QVERIFY(!reason.isEmpty());
            QCOMPARE(reason.contains(QStringLiteral("source")), missingSource);
            QVERIFY(!capability.value(QStringLiteral("available")).toBool());
        }
        QCOMPARE(runtime.documentVersion(), version);
        QCOMPARE(historyManager->nextUndoEntry(), undo);
    };
    verifySourceCapabilities(true);
    if (QTest::currentTestFailed())
        return;

    const auto nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled); });
    QPointer<ResourceCheckDialog> dialog;
    QTRY_VERIFY((dialog = TestSupport::visibleDialogForWindow<ResourceCheckDialog>(*host.window)));
    auto *page = dialog->findChild<AudioResourcePage *>();
    QVERIFY(page && dialog->formItem() && QTest::qWaitForWindowExposed(dialog));
    dialog->requestActivate();
    auto *table = audioResourceItem(*dialog, QStringLiteral("audioResourceTable"));
    auto *relink = audioResourceItem(*dialog, QStringLiteral("audioResourceRelink"));
    auto *confirm = audioResourceItem(*dialog, QStringLiteral("audioResourceConfirm"));
    QVERIFY(table && relink && confirm);
    QCOMPARE(table->property("rows").toInt(), 1);
    QCOMPARE(audioResourceCell(*page, 0, 2), missingPath);
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Missing"));
    QVERIFY(page->hasPendingIssues());
    QQuickItem *fileCell = nullptr;
    QTRY_VERIFY((fileCell = audioResourceItem(*dialog, QStringLiteral("audioResourceCell0_0"))) &&
                fileCell->isVisible());
    clickAudioResourceItem(*fileCell);
    QCOMPARE(table->property("currentRow").toInt(), 0);
    QVERIFY(relink->isEnabled());
    QVERIFY(!confirm->isEnabled());

    const auto chooseReplacement = [&](const QString &path, bool accept) {
        bool interacted = false;
        TestSupport::ModalDialogResponse<QFileDialog> chooseFile([&](QFileDialog &picker) {
            QVERIFY(picker.windowHandle());
            QCOMPARE(picker.windowHandle()->transientParent(), dialog.data());
            QCOMPARE(picker.windowModality(), Qt::WindowModal);
            QVERIFY(runtime.documentBusy(before.documentId));
            auto *name = picker.findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            enterResourceText(name, QDir::toNativeSeparators(path));
            if (QTest::currentTestFailed())
                return;
            if (accept) {
                auto *buttons = picker.findChild<QDialogButtonBox *>();
                QVERIFY(buttons);
                auto *open = buttons->button(QDialogButtonBox::Open);
                QVERIFY(open);
                QVERIFY(open->isEnabled());
                QTest::mouseClick(open, Qt::LeftButton);
            } else {
                QTest::keyClick(name, Qt::Key_Escape);
            }
            interacted = true;
        });
        clickAudioResourceItem(*relink);
        QVERIFY(interacted);
    };

    for (bool acceptInvalid : {false, true}) {
        chooseReplacement(acceptInvalid ? invalidPath : replacementPath, acceptInvalid);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!runtime.documentBusy(before.documentId));
        QCOMPARE(audio->path(), missingPath);
        QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
        QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Missing"));
        QVERIFY(page->hasPendingIssues());
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    }

    chooseReplacement(replacementPath, true);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(QDir::cleanPath(audio->path()), QDir::cleanPath(replacementPath));
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QCOMPARE(audio->audioInfo().sampleRate, 8000);
    QCOMPARE(audio->audioInfo().channels, 1);
    QVERIFY(!audio->audioInfo().peakCache.isEmpty());
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QCOMPARE(QDir::cleanPath(audioResourceCell(*page, 0, 2)), QDir::cleanPath(replacementPath));
    verifySourceCapabilities(false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
    QVERIFY(!page->hasPendingIssues());
    QVERIFY(!relink->isEnabled());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);

    historyManager->undo();
    QCOMPARE(audio->path(), missingPath);
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
    QCOMPARE(audioResourceCell(*page, 0, 2), missingPath);
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Missing"));
    QVERIFY(relink->isEnabled() && !confirm->isEnabled());
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QCOMPARE(QDir::cleanPath(audio->path()), QDir::cleanPath(replacementPath));
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
    QVERIFY(!relink->isEnabled() && !confirm->isEnabled());

    QVERIFY(TestSupport::clickDialogButton(*dialog, ResourceCheckDialog::tr("Close")));
    QTRY_VERIFY(dialog.isNull());
}
