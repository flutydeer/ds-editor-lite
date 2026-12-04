#include "tst_application_gui.h"
#include "../TestSupport/WindowDialogs.h"
#include "../TestSupport/MainMenuControls.h"
#include "../TestSupport/QuickItems.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Automation/Public/PublicAutomationHostAdapter.h"
#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include "UI/Dialogs/ResourceCheck/AudioResourcePage.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "Utils/UiLanguageManager.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/WaveFixture.h"

#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/AccentButton.h>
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
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QQuickWidget>
#include <QMessageBox>
#include <QPointer>
#include <QScopeGuard>
#include <QScreen>
#include <QStyleHints>
#include <QTimer>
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

    QPushButton *resourceButton(QWidget *parent, const QString &text) {
        for (auto *button : parent->findChildren<QPushButton *>()) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    }

    QQuickItem *packageControl(const QQuickWidget &view, const QString &name) {
        return TestSupport::findQuickItem(view.rootObject(),
                                          [&name](auto *item) { return item->objectName() == name; });
    }

    QPoint packageItemPosition(const QQuickWidget &view, QQuickItem *item) {
        return view.window()->windowHandle()->mapFromGlobal(view.mapToGlobal(
            TestSupport::quickCenter(item)));
    }

    void clickPackageControl(QQuickWidget &view, QQuickItem *item) {
        QVERIFY(item && view.window()->windowHandle());
        QTRY_VERIFY(item->isVisible() && item->isEnabled() && !item->size().isEmpty());
        auto *window = view.window()->windowHandle();
        const auto point = packageItemPosition(view, item);
        QTest::mouseMove(window, point);
        QTest::mouseClick(window, Qt::LeftButton, {}, point);
    }

    void filterPackageList(QQuickWidget &view, QQuickItem *search, const QString &text) {
        clickPackageControl(view, search);
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(search->hasActiveFocus());
        QTest::keySequence(&view, QKeySequence::SelectAll);
        QTest::keyClicks(&view, text);
        QTRY_COMPARE(search->property("text").toString(), text);
    }

    QQuickItem *audioResourceItem(const QQuickWidget &view, const QString &name) {
        return TestSupport::findQuickItem(view.rootObject(),
                                          [&name](QQuickItem *item) {
                                              return item->objectName() == name;
                                          });
    }

    QString audioResourceCell(const AudioResourcePage &page, int row, int column) {
        return page.data(page.index(row, column)).toString();
    }

    void clickAudioResourceItem(QQuickWidget &view, QQuickItem &item) {
        auto *window = view.window()->windowHandle();
        QVERIFY(window);
        const auto center = item.mapToScene(item.boundingRect().center()).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, {},
                          window->mapFromGlobal(view.mapToGlobal(center)));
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
    dialog.activateWindow();
    auto *view = dialog.findChild<QQuickWidget *>(QStringLiteral("pitchSources"));
    QVERIFY(view && view->rootObject());
    QTRY_VERIFY(view->isVisible());
    QVERIFY(!dialog.okButton()->isEnabled());
    QCOMPARE(dialog.selectedClipId, -1);
    QQuickItem *target = nullptr;
    QTRY_VERIFY(target = TestSupport::findQuickItem(view->rootObject(), [&](QQuickItem *item) {
        return item->property("modelData").toString().contains(second.path());
    }));
    QTest::mouseClick(view, Qt::LeftButton, {},
                      target->mapToScene(QPointF(16, target->height() / 2)).toPoint());
    QTRY_COMPARE(dialog.selectedClipId, second.id());
    QVERIFY(dialog.okButton()->isEnabled());
    QTest::keyClicks(view, "Fir");
    QTRY_COMPARE(dialog.selectedClipId, first.id());
    QTest::keyClick(view, Qt::Key_End);
    QTRY_COMPARE(dialog.selectedClipId, second.id());
    if (completion == QStringLiteral("accept"))
        QTest::mouseClick(dialog.okButton(), Qt::LeftButton);
    else if (completion == QStringLiteral("cancel"))
        QTest::mouseClick(dialog.cancelButton(), Qt::LeftButton);
    else if (completion == QStringLiteral("escape"))
        QTest::keyClick(view, Qt::Key_Escape);
    else
        QVERIFY(dialog.close());
    QTRY_VERIFY(!dialog.isVisible());
    const bool accepted = completion == QStringLiteral("accept");
    QCOMPARE(dialog.result(), accepted ? QDialog::Accepted : QDialog::Rejected);
    QCOMPARE(dialog.selectedClipId, accepted ? second.id() : -1);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QCOMPARE(historyManager->nextUndoEntry(), undoBefore);
}

void ApplicationGuiTests::packageSearchShowsTheSelectedPackageDetails() {
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->inferEngineEnvStatus.get(), AppStatus::ModuleStatus::Ready,
                              15000);
    QTRY_COMPARE_WITH_TIMEOUT(appStatus->packageModuleStatus.get(), AppStatus::ModuleStatus::Ready,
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
    TestSupport::MainWindowFixture fixture;
    fixture.show();
    if (QTest::currentTestFailed())
        return;
    const auto before = context->m_coreRuntime->documentVersion();
    auto *bar = fixture.window->menuView();
    QVERIFY(bar);
    QuickMenu *file = nullptr;
    QAction *manage = nullptr;
    const auto command = QCoreApplication::translate("MainMenuViewPrivate", "Manage packages");
    for (auto *menuAction : bar->actions()) {
        if (auto *menu = QuickMenu::fromAction(menuAction)) {
            for (auto *action : menu->actions()) {
                if (action->text() == command) {
                    manage = action;
                    file = menu;
                }
            }
        }
    }
    QVERIFY(file && manage);
    TestSupport::openMainMenu(*bar, *file);
    if (QTest::currentTestFailed())
        return;
    TestSupport::clickMenuRow(*bar, *file, *manage);
    if (QTest::currentTestFailed())
        return;
    PackageManagerDialog *dialog = nullptr;
    QTRY_VERIFY((dialog = TestSupport::visibleDialogForWindow<PackageManagerDialog>(*fixture.window)) &&
                dialog->isActiveWindow());
    QCOMPARE(dialog->windowModality(), Qt::ApplicationModal);
    auto *view = dialog->findChild<QQuickWidget *>(QStringLiteral("packageManagerView"));
    QVERIFY(view);
    auto *search = packageControl(*view, QStringLiteral("packageSearch"));
    auto *list = packageControl(*view, QStringLiteral("packageList"));
    auto *placeholder = packageControl(*view, QStringLiteral("packageDetailsPlaceholder"));
    auto *details = packageControl(*view, QStringLiteral("packageDetails"));
    auto *packageId = packageControl(*view, QStringLiteral("packageId"));
    auto *vendor = packageControl(*view, QStringLiteral("packageVendor"));
    auto *version = packageControl(*view, QStringLiteral("packageVersion"));
    auto *description = packageControl(*view, QStringLiteral("packageDescription"));
    auto *readme = packageControl(*view, QStringLiteral("packageReadme"));
    auto *scroll = packageControl(*view, QStringLiteral("packageDetailsScroll"));
    auto *website = packageControl(*view, QStringLiteral("openPackageWebsite"));
    auto *verify = packageControl(*view, QStringLiteral("verifyPackage"));
    QVERIFY(search && list);
    QVERIFY(placeholder);
    QVERIFY(details);
    QVERIFY(packageId);
    QVERIFY(vendor);
    QVERIFY(version);
    QVERIFY(description && readme && scroll && website);
    QVERIFY(verify);
    QTRY_VERIFY(placeholder->isVisible());

    auto *window = dialog->windowHandle();
    auto *grip = packageControl(*view, QStringLiteral("packagePaneGrip"));
    QVERIFY(window && grip);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    const auto visibleGrip = [&] {
        const QRect localGrip =
            grip->mapRectToScene(grip->boundingRect()).toAlignedRect().intersected(view->rect());
        return QRect(view->mapToGlobal(localGrip.topLeft()), localGrip.size())
            .intersected(window->screen()->availableGeometry());
    };
    QTRY_VERIFY(grip->isVisible() && !visibleGrip().isEmpty());
    const auto globalStart = visibleGrip().center();
    const auto dragStart = window->mapFromGlobal(globalStart);
    const auto dragEnd = dragStart + QPoint(65, 0);
    QCOMPARE(dialog->childAt(dialog->mapFromGlobal(globalStart)), view);
    QVERIFY(window->screen()->availableGeometry().contains(window->mapToGlobal(dragEnd)));
    const auto initialListWidth = list->width();
    {
        QTest::mouseMove(window, dragStart);
        QTest::mousePress(window, Qt::LeftButton, {}, dragStart);
        const auto release = qScopeGuard([&] {
            QTest::mouseRelease(window, Qt::LeftButton, {}, dragEnd);
        });
        QTest::mouseMove(window, dragEnd);
        QTRY_VERIFY(list->width() > initialListWidth);
    }
    QTRY_VERIFY(list->width() > initialListWidth);

    filterPackageList(*view, search, selectedPackage.id().toUpper());
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QQuickItem *row = nullptr;
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), 0) && row);
    clickPackageControl(*view, row);
    QTRY_VERIFY(details->isVisible());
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
        QTest::wheelEvent(window, packageItemPosition(*view, scroll), {0, -480});
        QTRY_VERIFY(scroll->property("contentY").toReal() > 0);
    }
    QVERIFY(verify->isEnabled());
    QVERIFY(verify->isVisible());

    const auto validation =
        context->m_coreRuntime->packages().validatePackage(selectedPackage.path());
    QVERIFY(validation);
    const bool nativeDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard(
        [&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogs); });
    bool verified = false;
    QTimer modalProbe;
    connect(&modalProbe, &QTimer::timeout, dialog, [&] {
        auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!message)
            return;
        modalProbe.stop();
        const auto close = qScopeGuard([&] {
            if (message->isVisible())
                message->close();
        });
        QCOMPARE(message->parentWidget(), dialog);
        QVERIFY(context->m_coreRuntime->documentBusy(before.documentId));
        if (validation.get().items.isEmpty()) {
            QCOMPARE(message->icon(), QMessageBox::Information);
            const auto expected = PackageManagerDialog::tr("No issues found in package:\n%1")
                                      .arg(selectedPackage.path());
            QCOMPARE(message->text(), expected);
        } else {
            const bool hasErrors = validation.get().hasErrors;
            QCOMPARE(message->icon(), hasErrors ? QMessageBox::Critical : QMessageBox::Warning);
            const auto expected =
                hasErrors ? PackageManagerDialog::tr("Package verification failed.")
                          : PackageManagerDialog::tr("Package verification completed with warnings.");
            QCOMPARE(message->text(), expected);
            for (const auto &issue : validation.get().items)
                QVERIFY(message->detailedText().contains(issue.message));
        }
        auto *ok = message->button(QMessageBox::Ok);
        QVERIFY(ok && ok->isVisible() && ok->isEnabled());
        QTest::mouseClick(ok, Qt::LeftButton);
        QCOMPARE(message->clickedButton(), ok);
        QTRY_VERIFY(!message->isVisible());
        verified = true;
    });
    modalProbe.start(1);
    clickPackageControl(*view, verify);
    modalProbe.stop();
    QVERIFY(verified);
    QVERIFY(!context->m_coreRuntime->documentBusy(before.documentId));
    dialog->activateWindow();
    QTRY_VERIFY(dialog->isActiveWindow());

    filterPackageList(*view, search, QStringLiteral("no-such-package-for-resource-search"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(list->property("count").toInt(), 0);
    QTRY_VERIFY(placeholder->isVisible());
    QVERIFY(!details->isVisible());
    clickPackageControl(*view, packageControl(*view, QStringLiteral("clearPackageSearch")));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(search->property("text").toString().isEmpty());
    QTRY_VERIFY(list->property("count").toInt() > 0);
    const auto publisher =
        selectedPackage.displayVendor(UiLanguageManager::currentBcp47Candidates());
    QVERIFY(!publisher.isEmpty());
    filterPackageList(*view, search, publisher.toUpper());
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTest::keyClick(view, Qt::Key_Tab);
    QTRY_VERIFY(list->hasActiveFocus());
    QTest::keyClick(view, Qt::Key_Home);
    QTRY_VERIFY(details->isVisible());
    QCOMPARE(packageId->property("text").toString(), selectedPackage.id());

    filterPackageList(*view, search, QStringLiteral("no-such-package-for-resource-search"));
    QTRY_VERIFY(placeholder->isVisible());
    filterPackageList(*view, search, selectedPackage.id());
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTRY_VERIFY(QMetaObject::invokeMethod(list, "itemAtIndex", qReturnArg(row), 0) && row);
    auto *device = QTest::createTouchDevice();
    const auto tap = packageItemPosition(*view, row);
    QTest::touchEvent(window, device).press(0, tap);
    QTest::touchEvent(window, device).release(0, tap);
    QTRY_COMPARE(packageId->property("text").toString(), selectedPackage.id());
    QTRY_VERIFY(details->isVisible());
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
    QPointer<PackageManagerDialog> closed = dialog;
    QVERIFY(dialog->close());
    QTRY_VERIFY(closed.isNull());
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
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto source = Automation::audioAssetSnapshotDto(*audio);
    QVERIFY(runtime.project().setAudioClipPathStatus(commandContext(),
                                                     Automation::ClipId(audio->id()), source,
                                                     AudioClip::PathStatus::Unconfirmed));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto onSavePoint = historyManager->isOnSavePoint();
    ResourceCheckDialog dialog({}, {audio->id()});
    dialog.show();
    dialog.activateWindow();
    auto *page = dialog.findChild<AudioResourcePage *>();
    auto *view = dialog.findChild<QQuickWidget *>(QStringLiteral("audioResourceView"));
    QVERIFY(page && view && view->rootObject());
    auto *table = audioResourceItem(*view, QStringLiteral("audioResourceTable"));
    auto *confirm = audioResourceItem(*view, QStringLiteral("audioResourceConfirm"));
    auto *relink = audioResourceItem(*view, QStringLiteral("audioResourceRelink"));
    QVERIFY(table && confirm && relink);
    QTRY_VERIFY(dialog.isActiveWindow() && view->isVisible());
    QCOMPARE(table->property("rows").toInt(), 1);
    QTRY_COMPARE(audioResourceCell(*page, 0, 3),
                 AudioResourcePage::tr("Matched by name, please confirm"));
    QVERIFY(page->hasPendingIssues());
    QVERIFY(!confirm->isEnabled() && !relink->isEnabled());
    auto *fileCell = audioResourceItem(*view, QStringLiteral("audioResourceCell0_0"));
    QVERIFY(fileCell);
    clickAudioResourceItem(*view, *fileCell);
    QTRY_VERIFY(table->hasActiveFocus());
    QTRY_COMPARE(table->property("currentRow").toInt(), 0);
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
        QTest::keyClick(dialog.windowHandle(), Qt::Key_Tab);
        QTRY_VERIFY(relink->hasActiveFocus());
        QTest::keyClick(dialog.windowHandle(), Qt::Key_Tab);
        QTRY_VERIFY(confirm->hasActiveFocus());
        QTest::keyClick(dialog.windowHandle(), Qt::Key_Space);
    }
    QCOMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QTRY_COMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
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
    QTRY_COMPARE(documentWorkflowController->projectPath(), projectPath);
    QTRY_VERIFY(!documentWorkflowController->busy());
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
    QTRY_VERIFY((dialog = TestSupport::visibleDialogForWindow<ResourceCheckDialog>(*host.window)) && dialog->isVisible());
    auto *page = dialog->findChild<AudioResourcePage *>();
    auto *view = dialog->findChild<QQuickWidget *>(QStringLiteral("audioResourceView"));
    QVERIFY(page && view && view->rootObject());
    dialog->activateWindow();
    auto *table = audioResourceItem(*view, QStringLiteral("audioResourceTable"));
    auto *relink = audioResourceItem(*view, QStringLiteral("audioResourceRelink"));
    auto *confirm = audioResourceItem(*view, QStringLiteral("audioResourceConfirm"));
    QVERIFY(table && relink && confirm);
    QCOMPARE(table->property("rows").toInt(), 1);
    QCOMPARE(audioResourceCell(*page, 0, 2), missingPath);
    QCOMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Missing"));
    QVERIFY(page->hasPendingIssues());
    QTRY_VERIFY(view->isVisible());
    auto *fileCell = audioResourceItem(*view, QStringLiteral("audioResourceCell0_0"));
    QVERIFY(fileCell);
    clickAudioResourceItem(*view, *fileCell);
    QTRY_COMPARE(table->property("currentRow").toInt(), 0);
    QVERIFY(relink->isEnabled());
    QVERIFY(!confirm->isEnabled());

    const auto chooseReplacement = [&](const QString &path, bool accept) {
        bool interacted = false;
        QElapsedTimer waitingForPicker;
        QTimer chooseFile;
        chooseFile.setInterval(10);
        connect(&chooseFile, &QTimer::timeout, dialog.data(), [&] {
            auto *active = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            bool owned = false;
            for (const QObject *ancestor = active; ancestor; ancestor = ancestor->parent()) {
                if (ancestor == dialog.data()) {
                    owned = true;
                    break;
                }
            }
            auto *picker = owned ? qobject_cast<QFileDialog *>(active) : nullptr;
            if (!picker) {
                if (waitingForPicker.hasExpired(5000)) {
                    chooseFile.stop();
                    if (owned)
                        active->reject();
                    QFAIL("The audio resource file picker did not become active");
                }
                return;
            }
            chooseFile.stop();
            const auto closeOnFailure = qScopeGuard([&] {
                if (QTest::currentTestFailed())
                    picker->reject();
            });
            QVERIFY(runtime.documentBusy(before.documentId));
            auto *name = picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            enterResourceText(name, QDir::toNativeSeparators(path));
            if (QTest::currentTestFailed())
                return;
            if (accept) {
                auto *buttons = picker->findChild<QDialogButtonBox *>();
                QVERIFY(buttons);
                auto *open = buttons->button(QDialogButtonBox::Open);
                QVERIFY(open);
                QVERIFY(open->isEnabled());
                QTest::mouseClick(open, Qt::LeftButton);
            } else {
                QTest::keyClick(name, Qt::Key_Escape);
            }
            QTRY_VERIFY(!picker->isVisible());
            interacted = true;
        });
        waitingForPicker.start();
        chooseFile.start();
        clickAudioResourceItem(*view, *relink);
        chooseFile.stop();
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
    QTRY_COMPARE(QDir::cleanPath(audioResourceCell(*page, 0, 2)),
                 QDir::cleanPath(replacementPath));
    verifySourceCapabilities(false);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
    QVERIFY(!page->hasPendingIssues());
    QVERIFY(!relink->isEnabled());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);

    historyManager->undo();
    QCOMPARE(audio->path(), missingPath);
    QTRY_COMPARE(audio->pathStatus(), AudioClip::PathStatus::Missing);
    QTRY_COMPARE(audioResourceCell(*page, 0, 2), missingPath);
    QTRY_COMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Missing"));
    QTRY_VERIFY(relink->isEnabled() && !confirm->isEnabled());
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QTRY_COMPARE(audio->pathStatus(), AudioClip::PathStatus::Normal);
    QTRY_COMPARE(audio->audioInfo().frames, 800);
    QCOMPARE(QDir::cleanPath(audio->path()), QDir::cleanPath(replacementPath));
    QTRY_COMPARE(audioResourceCell(*page, 0, 3), AudioResourcePage::tr("Resolved"));
    QTRY_VERIFY(!relink->isEnabled() && !confirm->isEnabled());

    auto *close = resourceButton(dialog, ResourceCheckDialog::tr("Close"));
    QVERIFY(close);
    QTest::mouseClick(close, Qt::LeftButton);
    QTRY_VERIFY(dialog.isNull());
}
