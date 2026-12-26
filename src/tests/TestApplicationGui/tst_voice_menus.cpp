#include "tst_application_gui.h"
#include "../TestSupport/QuickClipToolbar.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Dialogs/SpeakerMix/SingerChangeDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixList.h"
#include "UI/Controls/SingerMenuActions.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "Controller/TrackController.h"
#include "Utils/LanguageDisplayUtils.h"
#include "Utils/UiLanguageManager.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/SpeakerMixInput.h"
#include "../TestSupport/PointerInput.h"
#include "../TestSupport/WaveFixture.h"
#include "../TestSupport/GuiAppFixture.h"
#include "../TestSupport/WindowDialogs.h"

#include <lite/History/HistoryManager.h>
#include <lite/PackageManager/PackageManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/Voice/LanguageInfo.h>
#include <lite/ProjectModel/Voice/SpeakerInfo.h>
#include <lite/ProjectModel/Voice/LanguageCompatibility.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/Tasking/TaskManager.h>
#include <lite/GUI/Utils/WindowDialogs.h>

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QScopeGuard>
#include <QScreen>
#include <QQuickWindow>
#include <QWindow>
#include <QPointer>
#include <QTemporaryDir>
#include <QEvent>
#include <QtTest/QTest>

void ApplicationGuiTests::clipToolbarNameEditingKeepsTheOriginalTarget_data() {
    QTest::addColumn<bool>("secondAudio");
    QTest::newRow("singing-to-singing") << false;
    QTest::newRow("singing-to-audio") << true;
}

void ApplicationGuiTests::clipToolbarNameEditingKeepsTheOriginalTarget() {
    QFETCH(bool, secondAudio);
    QTemporaryDir files;
    QVERIFY(files.isValid());
    auto &runtime = *context->m_coreRuntime;
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto track;
    // The language control needs a singer that declares a convertible language.
    track.singerInfo = SingerInfo(
        {QStringLiteral("fixture"), QStringLiteral("fixture-package"), QVersionNumber(1, 0)},
        QStringLiteral("Fixture"),
        {SpeakerInfo(QStringLiteral("clear"), QStringLiteral("Clear"))},
        {LanguageInfo(QStringLiteral("cmn"), QStringLiteral("Chinese"), QStringLiteral("g2p"))},
        QStringLiteral("cmn"));
    track.singerInfo.setResolutionState(ResolutionState::Resolved);
    for (const auto &name : {QStringLiteral("First clip"), QStringLiteral("Second clip")}) {
        Automation::ClipDraftDto clip;
        clip.properties.name = name;
        clip.properties.length = 1920;
        clip.properties.clipLen = 1920;
        if (secondAudio && name == QStringLiteral("Second clip")) {
            clip.type = Automation::ClipDraftDto::Type::Audio;
            clip.audioPath = files.filePath(QStringLiteral("toolbar.wav"));
            QVERIFY(TestSupport::writeWave(clip.audioPath, QVector<float>(4800, 0.125f)));
        }
        track.clips.append(clip);
    }
    document.tracks = {track};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    const auto releaseAudio = qScopeGuard([&] {
        if (!secondAudio)
            return;
        QVERIFY(runtime.documents().commitNewDocument(
            commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    });
    Clip *first = nullptr;
    Clip *second = nullptr;
    for (auto *clip : context->m_appModel->tracks().first()->clips()) {
        if (clip->name() == QStringLiteral("First clip"))
            first = clip;
        else if (clip->name() == QStringLiteral("Second clip"))
            second = clip;
    }
    QVERIFY(first && second);
    QQuickWindow toolbarWindow;
    ClipEditorToolBarView toolbar;
    toolbar.attachQuickPresentation(toolbarWindow.contentItem());
    toolbar.setDataContext(first);
    // The editing checks require every control to remain inline.
    TestSupport::showQuickEditorWindow(toolbarWindow, {qMax(1100, toolbar.sizeHint().width()), 48});
    auto *label = TestSupport::ClipBar::control(toolbar, "leClipName");
    auto *noteTool = TestSupport::ClipBar::control(toolbar, "btnNotePencil");
    QVERIFY(label && noteTool);
    QTRY_VERIFY(toolbarWindow.isActive() && label->isVisible() && label->isEnabled());
    QVERIFY(noteTool->isVisible() && noteTool->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);
    const auto edit = [&](const char *text) {
        TestSupport::ClipBar::click(toolbar, label, true);
        QTRY_VERIFY(TestSupport::ClipBar::field(label));
        TestSupport::ClipBar::type(TestSupport::ClipBar::field(label), QString::fromLatin1(text));
    };
    edit("Canceled name");
    if (QTest::currentTestFailed())
        return;
    TestSupport::ClipBar::key(toolbar, label, Qt::Key_Escape);
    QCOMPARE(first->name(), QStringLiteral("First clip"));
    QCOMPARE(label->property("text").toString(), first->name());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    edit("Committed before switching");
    if (QTest::currentTestFailed())
        return;
    toolbar.setDataContext(second);
    QCOMPARE(first->name(), QStringLiteral("Committed before switching"));
    QCOMPARE(second->name(), QStringLiteral("Second clip"));
    QCOMPARE(label->property("text").toString(), second->name());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    QCOMPARE(noteTool->isVisible(), !secondAudio);
    QCOMPARE(noteTool->isEnabled(), !secondAudio);
    edit("Edited second clip");
    if (QTest::currentTestFailed())
        return;
    TestSupport::ClipBar::key(toolbar, label, Qt::Key_Return);
    QCOMPARE(second->name(), QStringLiteral("Edited second clip"));
    QCOMPARE(label->property("text").toString(), second->name());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(second->name(), QStringLiteral("Second clip"));
    QCOMPARE(first->name(), QStringLiteral("Committed before switching"));
    QCOMPARE(label->property("text").toString(), second->name());
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(first->name(), QStringLiteral("First clip"));
    QCOMPARE(label->property("text").toString(), second->name());
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
    const auto beforeReturn = runtime.documentVersion();
    const auto beforeReturnModel = TestSupport::projectSnapshot(*context->m_appModel);
    toolbar.setDataContext(first);
    QCOMPARE(label->property("text").toString(), first->name());
    QVERIFY(noteTool->isVisible() && noteTool->isEnabled());
    QCOMPARE(runtime.documentVersion(), beforeReturn);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeReturnModel);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::voiceMenusApplyPresetsToTheChosenTarget_data() {
    QTest::addColumn<bool>("clipTarget");
    QTest::newRow("clip-toolbar") << true;
    QTest::newRow("track-header") << false;
}

void ApplicationGuiTests::voiceMenusApplyPresetsToTheChosenTarget() {
    const auto cursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(cursor); });
    QFETCH(bool, clipTarget);
    SingerInfo singer;
    for (const auto &package : packageManager->installedPackages().successfulPackages) {
        for (const auto &candidate : package.singers()) {
            if (candidate.singerId() == TestSupport::fixtureSingerId())
                singer = candidate;
        }
    }
    QVERIFY(!singer.isEmpty());
    if (singer.speakers().size() < 2)
        QSKIP("The selected voicebank needs two speakers for the mix preset menu");
    const auto first = singer.speakers().first();
    const auto second = singer.speakers().at(1);
    auto &runtime = *context->m_coreRuntime;
    QQuickWindow host;
    std::unique_ptr<TrackEditorView> tracks;
    std::unique_ptr<ClipEditorToolBarView> toolbar;
    if (!clipTarget) {
        tracks = std::make_unique<TrackEditorView>();
        tracks->attachQuickPresentation(host.contentItem());
    }
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto clip;
    clip.properties.name = QStringLiteral("Voice menu target");
    clip.properties.length = 1920;
    clip.properties.clipLen = 1920;
    Automation::TrackDraftDto track;
    track.name = QStringLiteral("Inherited voice");
    track.singerInfo = singer;
    track.speakerInfo = first;
    track.clips = {clip};
    document.tracks = {track};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    auto *modelTrack = context->m_appModel->tracks().first();
    auto *modelClip = qobject_cast<SingingClip *>(*modelTrack->clips().begin());
    QVERIFY(modelClip && modelClip->usesTrackVoiceContext());
    SpeakerMixPreset preset;
    preset.name = QStringLiteral("Menu blend");
    preset.packageId = singer.packageId();
    preset.packageVersion = singer.packageVersion();
    preset.singerId = singer.singerId();
    preset.sources = {{first}, {second}};
    preset.fixedWeights = {0.3};
    const auto saved = SpeakerMixPresetStore::savePreset(preset);
    QVERIFY(saved);
    const auto cleanup =
        qScopeGuard([&] { QVERIFY(SpeakerMixPresetStore::deletePreset(saved->id)); });
    if (clipTarget) {
        toolbar = std::make_unique<ClipEditorToolBarView>();
        toolbar->setDataContext(modelClip);
        toolbar->attachQuickPresentation(host.contentItem());
    }
    auto *combo = toolbar ? TestSupport::ClipBar::control(*toolbar, "cbClipSinger") : nullptr;
    auto *sidebar = tracks ? tracks->trackList() : nullptr;
    QVERIFY(clipTarget ? combo != nullptr : sidebar && sidebar->trackAt(0));
    auto *commands = clipTarget ? toolbar->singerActions() : sidebar->trackAt(0)->singerActions();
    if (!clipTarget)
        TestSupport::placeWindowOnScreen(host, {1100, 400});
    TestSupport::showQuickEditorWindow(host, clipTarget ? QSize(1100, 48) : host.size());
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto title = singer.displayName(UiLanguageManager::currentBcp47Candidates());
    const auto followTrackLabel = SingerMenuActions::tr("Follow Track");
    historyManager->reset();
    if (clipTarget) {
        QTRY_VERIFY(combo->isVisible() && combo->isEnabled());
        QVERIFY(combo->property("text").toString().startsWith(followTrackLabel + " ("));
    } else {
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = TestSupport::sidebarControl(sidebar, 0, QStringLiteral("cbSinger"))) &&
                    field->isVisible() && field->isEnabled() && !field->size().isEmpty());
        QTRY_COMPARE(field->property("text").toString(), commands->currentText());
        TestSupport::polishQuickLayout(*field);
        auto *hint = sidebar->rootObject()->findChild<QObject *>(QStringLiteral("trackSingerHint"));
        auto *menu = sidebar->rootObject()->findChild<QObject *>(QStringLiteral("trackSingerMenu"));
        QVERIFY(hint && menu);
        const auto before = runtime.documentVersion();
        const auto away = TestSupport::quickCenter(tracks->canvas());
        TestSupport::hoverWindowAtGlobal(host, host.mapToGlobal(away));
        QTRY_VERIFY(!field->property("hovered").toBool());
        const auto fieldPoint = TestSupport::quickCenter(field);
        QVERIFY(sidebar->rootObject()->contains(sidebar->rootObject()->mapFromScene(fieldPoint)));
        QVERIFY(QGuiApplication::screenAt(host.mapToGlobal(fieldPoint)));
        TestSupport::hoverWindowAtGlobal(host, host.mapToGlobal(fieldPoint));
        QTRY_VERIFY(hint->property("opened").toBool());
        QCOMPARE(hint->property("text").toString(), commands->currentText());
        QVERIFY(host.isActive());
        QTest::mouseClick(&host, Qt::LeftButton, {}, fieldPoint);
        QQuickWindow *menuWindow = nullptr;
        QTRY_VERIFY((menuWindow = TestSupport::openedPopupWindow(menu)));
        QVERIFY(!hint->property("visible").toBool());

        QQuickItem *branch = nullptr;
        QTRY_VERIFY((branch = TestSupport::popupControl({}, title, true)));
        QCOMPARE(branch->window(), menuWindow);
        const auto branchPoint = TestSupport::quickCenter(branch);
        const auto globalBranchPoint = menuWindow->mapToGlobal(branchPoint);
        QVERIFY(QRect(QPoint(), menuWindow->size()).contains(branchPoint));
        QVERIFY(QGuiApplication::screenAt(globalBranchPoint));
        const QPointer<QObject> submenu = branch->property("subMenu").value<QObject *>();
        TestSupport::hoverWindowAtGlobal(*menuWindow, globalBranchPoint);
        QQuickWindow *submenuWindow = nullptr;
        QTRY_VERIFY((submenuWindow = TestSupport::openedPopupWindow(submenu)));
        QTest::keyClick(submenuWindow, Qt::Key_Escape);
        QTRY_VERIFY(submenu && !submenu->property("visible").toBool() &&
                    TestSupport::openedPopupWindow(menu) == menuWindow);
        QTest::keyClick(menuWindow, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool() && host.isActive() &&
                    (host.activeFocusItem() == sidebar->rootObject() ||
                     sidebar->rootObject()->isAncestorOf(host.activeFocusItem())));
        TestSupport::hoverWindowAtGlobal(host, host.mapToGlobal(away));
        QVERIFY(!hint->property("visible").toBool());

        field->forceActiveFocus(Qt::TabFocusReason);
        QVERIFY(field->hasActiveFocus());
        QTest::keyClick(&host, Qt::Key_Space);
        QTRY_VERIFY((menuWindow = TestSupport::openedPopupWindow(menu)));
        QTest::keyClick(menuWindow, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool() && host.isActive() &&
                    field->hasActiveFocus());
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
    }
    const auto choose = [&](const QString &text, bool followTrack = false) {
        if (clipTarget)
            TestSupport::ClipBar::click(*toolbar, combo);
        else {
            auto *field = TestSupport::sidebarControl(sidebar, 0, QStringLiteral("cbSinger"));
            QVERIFY(field && field->isEnabled());
            QTest::mouseClick(&host, Qt::LeftButton, {}, TestSupport::quickCenter(field));
        }
        if (!followTrack) {
            TestSupport::choosePopupSubmenuAction(title, text);
            return;
        }
        QQuickItem *entry = nullptr;
        QTRY_VERIFY2((entry = TestSupport::popupControl(QStringLiteral("quickMenuAction"), text)),
                     qPrintable(text));
        TestSupport::clickPopupControl(entry);
    };
    const auto mix = [&] {
        return clipTarget ? modelClip->speakerMixData() : modelTrack->speakerMixData();
    };
    choose(saved->name);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(mix().mode, SpeakerMixModel::SingerSourceMode::FixedMix);
    QCOMPARE(mix().fixedWeights, QVector<double>{0.3});
    QCOMPARE(mix().sourcePresetId, saved->id);
    QVERIFY(commands->currentText().contains(saved->name));
    QCOMPARE(modelClip->usesTrackVoiceContext(), !clipTarget);
    if (clipTarget) {
        QCOMPARE(modelTrack->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::Single);
        QVERIFY(combo->property("text").toString().contains(saved->name));
        QVERIFY(!combo->property("text").toString().startsWith(followTrackLabel));
    } else {
        QCOMPARE(modelClip->speakerMixData().fixedWeights, QVector<double>{0.3});
    }

    const auto presetVersion = runtime.documentVersion();
    const auto *presetEdit = historyManager->nextUndoEntry();
    {
        bool inspected = false;
        QPointer<SpeakerMixDialog> openDialog;
        TestSupport::ModalDialogResponse<SpeakerMixDialog> answer([&](SpeakerMixDialog &dialog) {
            openDialog = &dialog;
            auto *list = dialog.sources();
            QVERIFY(list);
            QCOMPARE(list->getValues(), QVector<int>({30, 70}));
            QVERIFY(SpeakerMixInput::complete(dialog, true));
            inspected = true;
        });
        choose(SingerMenuActions::tr("Manage mix presets..."));
        QTRY_VERIFY(inspected && !openDialog);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(runtime.documentVersion(), presetVersion);
        QCOMPARE(historyManager->nextUndoEntry(), presetEdit);
        QCOMPARE(mix().sourcePresetId, saved->id);
        QVERIFY(commands->currentText().contains(saved->name));
    }

    choose(second.displayName(UiLanguageManager::currentBcp47Candidates()));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(modelClip->speakerInfo().id(), second.id());
    QCOMPARE(commands->currentSpeaker().id(), second.id());
    QCOMPARE(mix().mode, SpeakerMixModel::SingerSourceMode::Single);
    if (clipTarget) {
        QCOMPARE(modelTrack->speakerInfo().id(), first.id());
        choose(followTrackLabel, true);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(modelClip->usesTrackVoiceContext());
        QVERIFY(combo->property("text").toString().startsWith(followTrackLabel + " ("));
        QCOMPARE(modelClip->speakerInfo().id(), first.id());
        QVERIFY(runtime.history().undo(commandContext()));
        QVERIFY(!modelClip->usesTrackVoiceContext());
        QCOMPARE(modelClip->speakerInfo().id(), second.id());
    }
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(mix().mode, SpeakerMixModel::SingerSourceMode::FixedMix);
    QVERIFY(commands->currentText().contains(saved->name));
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(modelClip->speakerInfo().id(), first.id());
    QVERIFY(modelClip->usesTrackVoiceContext());
    QCOMPARE(mix().mode, SpeakerMixModel::SingerSourceMode::Single);
    QVERIFY(!historyManager->canUndo());

    if (clipTarget) {
        auto onlySpeaker = singer;
        onlySpeaker.setSpeakers({first});
        PackageInfo package(singer.packageId(), singer.packageVersion());
        for (int i = 0; i < 64; ++i)
            package.addSinger(SingerInfo({QString::number(i), package.id(), package.version()},
                                         QStringLiteral("Singer %1").arg(i), {first}));
        package.addSinger(onlySpeaker);
        commands->setItems({package});
        TestSupport::ClipBar::click(*toolbar, combo);
        QQuickItem *follow = nullptr;
        const auto action = QStringLiteral("quickMenuAction");
        QTRY_VERIFY((follow = TestSupport::popupControl(action, followTrackLabel)));
        auto *popup = follow->window();
        auto *menu = follow->property("menu").value<QObject *>();
        QVERIFY(popup && menu);
        auto *viewport = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(viewport);
        const auto available = popup->screen()->availableGeometry();
        QTRY_VERIFY(popup->height() <= available.height());
        // Keyboard navigation must scroll the last singer into the clickable viewport.
        QQuickItem *entry = nullptr;
        const int count = menu->property("count").toInt();
        for (int i = 0; i < count; ++i) {
            QTest::keyClick(popup, Qt::Key_Down);
            entry = TestSupport::popupControl(action, title);
            if (entry && entry->property("highlighted").toBool())
                break;
        }
        QTRY_VERIFY((entry = TestSupport::popupControl(action, title)) &&
                    entry->property("highlighted").toBool());
        QTRY_VERIFY(viewport->boundingRect().adjusted(-1, -1, 1, 1).contains(
            entry->mapRectToItem(viewport, entry->boundingRect())));
        QVERIFY(available.contains(popup->mapToGlobal(TestSupport::quickCenter(entry))));
        TestSupport::clickPopupControl(entry);
        QVERIFY(!modelClip->usesTrackVoiceContext());
        QCOMPARE(modelClip->singerInfo().identifier(), singer.identifier());
        QCOMPARE(modelClip->speakerInfo().id(), first.id());
        QVERIFY(runtime.history().undo(commandContext()));
        QVERIFY(modelClip->usesTrackVoiceContext());
        return;
    }

    const auto supported = LanguageCompatibility::supportedLanguages(singer);
    QString unsupported;
    for (const auto &language : {QStringLiteral("jpn"), QStringLiteral("deu"),
                                 QStringLiteral("fra")}) {
        if (!supported.contains(language)) {
            unsupported = language;
            break;
        }
    }
    QVERIFY(!unsupported.isEmpty());
    const Automation::NoteDraftDto note{.length = 480,
                                        .lyric = QStringLiteral("la"),
                                        .language = unsupported};
    QVERIFY(runtime.notes().insertNotes(commandContext(), Automation::ClipId(modelClip->id()),
                                        {note}));
    QCoreApplication::processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    historyManager->reset();
    const auto before = runtime.documentVersion();
    for (const bool accept : {false, true}) {
        bool answered = false;
        TestSupport::ModalDialogResponse<MessageDialog> answer([&](MessageDialog &dialog) {
            QCOMPARE(dialog.transientParent(), &host);
            QCOMPARE(dialog.title(), SingerChangeDialog::tr("Change Singer"));
            QVERIFY(dialog.message().contains(LanguageDisplayUtils::displayName(unsupported)));
            QCOMPARE(runtime.documentVersion(), before);
            const auto choice = accept ? SingerChangeDialog::tr("Continue")
                                       : SingerChangeDialog::tr("Cancel");
            connect(&dialog, &MessageDialog::buttonChosen, &host, [&] {
                answered = true;
                QCOMPARE(runtime.documentVersion().revision, before.revision + (accept ? 1 : 0));
                QCOMPARE(historyManager->canUndo(), accept);
            }, Qt::SingleShotConnection);
            QVERIFY(TestSupport::clickDialogButton(dialog, choice));
        });
        choose(saved->name);
        QTRY_VERIFY(answered);
        if (QTest::currentTestFailed())
            return;
    }
    QCOMPARE(modelTrack->speakerMixData().sourcePresetId, saved->id);
    QCOMPARE(modelClip->speakerMixData(), modelTrack->speakerMixData());
    const auto *conflictedNote = modelClip->notes().toList().value(0);
    QVERIFY(conflictedNote);
    QCOMPARE(conflictedNote->language(), unsupported);
    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(modelTrack->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::Single);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::singerMenuTracksPresetChangesAcrossTracks() {
    const auto cursor = QCursor::pos();
    const auto restore = qScopeGuard([&] { QCursor::setPos(cursor); });
    SingerInfo singer;
    for (const auto &package : packageManager->installedPackages().successfulPackages) {
        for (const auto &candidate : package.singers()) {
            if (candidate.singerId() == TestSupport::fixtureSingerId())
                singer = candidate;
        }
    }
    QVERIFY(!singer.isEmpty());
    const auto voices = singer.speakers();
    if (voices.size() < 2)
        QSKIP("The selected voicebank needs two speakers for the mix preset menu");
    QQuickWindow host;
    TrackEditorView tracks;
    tracks.attachQuickPresentation(host.contentItem());
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto track;
    track.singerInfo = singer;
    track.speakerInfo = voices.last();
    document.tracks = {track, track};
    QVERIFY(context->m_coreRuntime->documents().commitNewDocument(commandContext(), document));
    TestSupport::showQuickEditorWindow(host, {1100, 440});
    QCursor::setPos(host.mapToGlobal(QPoint(5, 5)));
    const auto model = context->m_appModel->tracks();
    const auto title = singer.displayName(UiLanguageManager::currentBcp47Candidates());
    auto *sidebar = tracks.trackList();
    auto *field = TestSupport::sidebarControl(sidebar, 0, QStringLiteral("cbSinger"));
    QVERIFY(field && field->isEnabled());
    field->forceActiveFocus(Qt::TabFocusReason);
    QTest::keyClick(&host, Qt::Key_Space);
    QQuickItem *branch = nullptr;
    QTRY_VERIFY((branch = TestSupport::popupControl({}, title, true)));
    auto *menu = branch->property("menu").value<QObject *>();
    QVERIFY(menu);
    const int count = menu->property("count").toInt();
    for (int i = 0; i < count && !branch->property("highlighted").toBool(); ++i)
        QTest::keyClick(branch->window(), Qt::Key_Down);
    QVERIFY(branch->property("highlighted").toBool());
    QTest::keyClick(branch->window(), QGuiApplication::isRightToLeft() ? Qt::Key_Left
                                                                      : Qt::Key_Right);
    QQuickItem *first = nullptr;
    const auto voice = voices.first().displayName(UiLanguageManager::currentBcp47Candidates());
    QTRY_VERIFY((first = TestSupport::popupControl(QStringLiteral("quickMenuAction"), voice)));
    QVERIFY(first->property("highlighted").toBool());
    QTest::keyClick(first->window(), Qt::Key_Return);
    QTRY_COMPARE(model[0]->speakerInfo().id(), voices.first().id());
    QCOMPARE(model[1]->speakerInfo().id(), voices.last().id());

    const auto choose = [&](int row, const QString &label) {
        auto *target = TestSupport::sidebarControl(sidebar, row, QStringLiteral("cbSinger"));
        QVERIFY(target && target->isEnabled() && target->isVisible());
        TestSupport::clickSidebarItem(sidebar, target);
        TestSupport::choosePopupSubmenuAction(title, label);
    };
    auto preset = SpeakerMixPresetStore::savePreset({.name = QStringLiteral("Blend"),
                                                     .packageId = singer.packageId(),
                                                     .singerId = singer.singerId(),
                                                     .packageVersion = singer.packageVersion(),
                                                     .sources = {{voices.first()}, {voices.last()}},
                                                     .fixedWeights = {0.3}});
    QVERIFY(preset);
    const auto cleanup = qScopeGuard([&] {
        if (preset)
            QVERIFY(SpeakerMixPresetStore::deletePreset(preset->id));
    });
    choose(0, preset->name);
    QCOMPARE(model[0]->speakerMixData().sourcePresetId, preset->id);
    preset->name = QStringLiteral("Renamed blend");
    preset->fixedWeights = {0.6};
    QVERIFY(SpeakerMixPresetStore::savePreset(*preset));
    choose(0, preset->name);
    QCOMPARE(model[0]->speakerMixData().fixedWeights, QVector<double>{0.6});
    QVERIFY(model[1]->speakerMixData().sourcePresetId.isEmpty());
    choose(1, preset->name);
    QCOMPARE(model[1]->speakerMixData().sourcePresetId, preset->id);

    QVERIFY(SpeakerMixPresetStore::deletePreset(preset->id));
    preset->id.clear();
    preset->fixedWeights = {0.4};
    preset = SpeakerMixPresetStore::savePreset(*preset);
    QVERIFY(preset);
    choose(1, preset->name);
    QCOMPARE(model[1]->speakerMixData().sourcePresetId, preset->id);
    QCOMPARE(model[1]->speakerMixData().fixedWeights, QVector<double>{0.4});
    QCOMPARE(model[0]->speakerMixData().fixedWeights, QVector<double>{0.6});
}

void ApplicationGuiTests::clipVoicePresetMenusConfirmLanguageRepair_data() {
    QTest::addColumn<QString>("entry");
    QTest::addColumn<QString>("answer");
    QTest::addColumn<QString>("bump");

    QTest::newRow("preset-cancel")
        << QStringLiteral("preset") << QStringLiteral("cancel") << QStringLiteral("none");
    QTest::newRow("preset-keep") << QStringLiteral("preset") << QStringLiteral("keep")
                                 << QStringLiteral("none");
    QTest::newRow("preset-stale-confirmation")
        << QStringLiteral("preset") << QStringLiteral("keep") << QStringLiteral("confirm");
    QTest::newRow("manage-repair")
        << QStringLiteral("manage") << QStringLiteral("repair") << QStringLiteral("none");
    QTest::newRow("manage-stale-mix-dialog")
        << QStringLiteral("manage") << QStringLiteral("keep") << QStringLiteral("manage");
}

void ApplicationGuiTests::clipVoicePresetMenusConfirmLanguageRepair() {
    const auto cursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(cursor); });
    QFETCH(QString, entry);
    QFETCH(QString, answer);
    QFETCH(QString, bump);

    SingerInfo singer;
    for (const auto &package : packageManager->installedPackages().successfulPackages) {
        for (const auto &candidate : package.singers()) {
            if (candidate.singerId() == TestSupport::fixtureSingerId())
                singer = candidate;
        }
    }
    QVERIFY(!singer.isEmpty());
    if (singer.speakers().size() < 2)
        QSKIP("The selected voicebank needs two speakers for the mix preset menu");
    const auto first = singer.speakers().first();
    const auto second = singer.speakers().at(1);
    const auto targetFallback = LanguageCompatibility::fallbackLanguage(singer);
    QVERIFY(!targetFallback.isEmpty());
    // The clip keeps its own singer with another default language, so applying
    // the installed singer's preset really crosses a language boundary.
    QString clipFallback;
    for (const auto &language : singer.languages()) {
        if (language.id() != targetFallback && !language.id().isEmpty())
            clipFallback = language.id();
    }
    QVERIFY(!clipFallback.isEmpty());
    QString unsupported;
    for (const auto &candidate :
         {QStringLiteral("jpn"), QStringLiteral("deu"), QStringLiteral("fra")}) {
        if (!LanguageCompatibility::supportedLanguages(singer).contains(candidate)) {
            unsupported = candidate;
            break;
        }
    }
    QVERIFY(!unsupported.isEmpty());
    QVERIFY(!LanguageCompatibility::supportedLanguages(singer).contains(unsupported));
    QVERIFY(LanguageCompatibility::supportedLanguages(singer).contains(clipFallback));
    SingerInfo clipSinger(
        {TestSupport::fixtureSingerId(), singer.packageId(), singer.packageVersion()},
        singer.name(), singer.speakers(), singer.languages(), clipFallback);
    clipSinger.setResolutionState(ResolutionState::Resolved);
    QCOMPARE(LanguageCompatibility::fallbackLanguage(clipSinger), clipFallback);

    auto &runtime = *context->m_coreRuntime;
    auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::ClipDraftDto clipDraft;
    clipDraft.properties.name = QStringLiteral("Language repair target");
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    Automation::TrackDraftDto trackDraft;
    trackDraft.name = QStringLiteral("Language repair track");
    trackDraft.singerInfo = singer;
    trackDraft.speakerInfo = first;
    trackDraft.clips = {clipDraft};
    document.tracks = {trackDraft};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), document));
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    auto *modelTrack = context->m_appModel->tracks().first();
    auto *modelClip = qobject_cast<SingingClip *>(*modelTrack->clips().begin());
    QVERIFY(modelClip);

    SpeakerMixPreset preset;
    preset.name = QStringLiteral("Language preset");
    preset.packageId = singer.packageId();
    preset.packageVersion = singer.packageVersion();
    preset.singerId = singer.singerId();
    preset.sources = {{first}, {second}};
    preset.fixedWeights = {0.3};
    const auto saved = SpeakerMixPresetStore::savePreset(preset);
    QVERIFY(saved);
    const auto cleanup =
        qScopeGuard([&] { QVERIFY(SpeakerMixPresetStore::deletePreset(saved->id)); });

    QQuickWindow toolbarWindow;
    ClipEditorToolBarView toolbar;
    toolbar.attachQuickPresentation(toolbarWindow.contentItem());
    toolbar.setDataContext(modelClip);
    // The adaptive toolbar must lay the singer menu out inline, otherwise the
    // preset entries are unreachable.
    TestSupport::showQuickEditorWindow(toolbarWindow, {qMax(1100, toolbar.sizeHint().width()), 48});
    auto *combo = TestSupport::ClipBar::control(toolbar, "cbClipSinger");
    QVERIFY(combo);
    QTRY_VERIFY(toolbarWindow.isActive() && combo->isVisible() && combo->isEnabled());

    const auto drain = [&] {
        QCoreApplication::processEvents();
        QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    // The commit queued a zero-delay resolution that replaces this synthesized
    // singer by identifier, so it has to run before the source below is installed.
    drain();
    auto *resolvedNote = new Note(modelClip);
    resolvedNote->setLocalStart(0);
    resolvedNote->setLength(480);
    resolvedNote->setKeyIndex(60);
    resolvedNote->setLyric(QStringLiteral("la"));
    modelClip->insertNote(resolvedNote);
    auto *declaredNote = new Note(modelClip);
    declaredNote->setLocalStart(480);
    declaredNote->setLength(480);
    declaredNote->setKeyIndex(62);
    declaredNote->setLyric(QStringLiteral("ka"));
    modelClip->insertNote(declaredNote);
    PhonemeName onset;
    onset.language = clipFallback;
    onset.name = QStringLiteral("n");
    onset.isOnset = true;
    PhonemeName vowel;
    vowel.language = clipFallback;
    vowel.name = QStringLiteral("i");
    vowel.isOnset = false;
    modelClip->setOwnSingerAndSpeaker(clipSinger, first);
    resolvedNote->setLanguage(QString());
    resolvedNote->setPronunciation(Note::Edited, QStringLiteral("laa"));
    resolvedNote->setPhonemeNameSeq(Note::Original, {onset, vowel});
    resolvedNote->setPhonemeNameSeq(Note::Edited, {onset, vowel});
    declaredNote->setLanguage(unsupported);
    declaredNote->setPronunciation(Note::Edited, QStringLiteral("manual"));
    // Let pronunciation and phoneme inference finish before capturing the baseline.
    drain();
    QVERIFY2(modelClip->fallbackLanguage() == clipFallback &&
                 resolvedNote->pronunciation().edited == QStringLiteral("laa") &&
                 resolvedNote->phonemes().nameSeq.isEdited() &&
                 declaredNote->language() == unsupported &&
                 declaredNote->pronunciation().edited == QStringLiteral("manual"),
             "package resolution moved the installed source singer");
    const auto before = runtime.documentVersion();
    historyManager->reset();
    const auto beforeModel = TestSupport::projectSnapshot(*context->m_appModel);

    bool confirmSeen = false;
    bool mixDialogSeen = false;
    bool answered = false;
    QPointer<MessageDialog> openConfirmation;
    bool bumped = false;
    const auto bumpRevision = [&] {
        if (bumped)
            return;
        bumped = true;
        QVERIFY(runtime.project().renameClip(commandContext(), Automation::ClipId(modelClip->id()),
                                             QStringLiteral("Bumped")));
    };
    const auto expectUntouched = [&] {
        QCOMPARE(modelClip->fallbackLanguage(), clipFallback);
        QCOMPARE(modelClip->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::Single);
        QCOMPARE(resolvedNote->pronunciation().edited, QStringLiteral("laa"));
        QCOMPARE(declaredNote->language(), unsupported);
        QCOMPARE(declaredNote->pronunciation().edited, QStringLiteral("manual"));
    };
    const auto verifyAnswer = [&] {
        answered = true;
        QVERIFY(!WindowDialogs::DialogExecution::activeFor(context->services()));
        QCOMPARE(mixDialogSeen, entry == QStringLiteral("manage"));
        if (answer == QStringLiteral("cancel")) {
            expectUntouched();
            QCOMPARE(runtime.documentVersion(), before);
            QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
            QVERIFY(!historyManager->canUndo());
            return;
        }
        if (bump != QStringLiteral("none")) {
            QVERIFY(bumped);
            expectUntouched();
            // Only the document edit that raced the confirmation reached the model.
            QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
            return;
        }

        QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
        QCOMPARE(modelClip->fallbackLanguage(), targetFallback);
        const auto mix = modelClip->speakerMixData();
        QCOMPARE(mix.mode, SpeakerMixModel::SingerSourceMode::FixedMix);
        QCOMPARE(mix.sources.size(), 2);
        QVERIFY2(resolvedNote->pronunciation().edited.isEmpty(),
                 "the resolved language moves with the applied route");
        QVERIFY(resolvedNote->phonemes().nameSeq.original.isEmpty());
        QVERIFY(resolvedNote->phonemes().nameSeq.isEdited());
        if (answer == QStringLiteral("keep")) {
            QCOMPARE(declaredNote->language(), unsupported);
            QCOMPARE(declaredNote->pronunciation().edited, QStringLiteral("manual"));
        } else {
            QCOMPARE(declaredNote->language(), targetFallback);
            QVERIFY(declaredNote->pronunciation().edited.isEmpty());
        }
    };
    TestSupport::ModalDialogResponse<SpeakerMixDialog> respondToMix([&](SpeakerMixDialog &mix) {
        QVERIFY(!mixDialogSeen);
        mixDialogSeen = true;
        QVERIFY(WindowDialogs::DialogExecution::activeFor(context->services()));
        if (bump == QStringLiteral("manage"))
            bumpRevision();
        QVERIFY(SpeakerMixInput::complete(mix, true));
    });
    TestSupport::ModalDialogResponse<MessageDialog> respondToConfirmation([&](MessageDialog &confirm) {
        QVERIFY(!confirmSeen);
        confirmSeen = true;
        openConfirmation = &confirm;
        QVERIFY(WindowDialogs::DialogExecution::activeFor(context->services()));
        QCOMPARE(confirm.title(), SingerChangeDialog::tr("Change Singer"));
        const auto cancel = SingerChangeDialog::tr("Cancel");
        const auto keep = SingerChangeDialog::tr("Keep Languages");
        const auto repair =
            SingerChangeDialog::tr("Repair to %1").arg(LanguageDisplayUtils::displayName(targetFallback));
        auto *controls = QAccessible::queryAccessibleInterface(&confirm);
        QVERIFY2(TestSupport::visibleControl(controls, QAccessible::Button, cancel) &&
                     TestSupport::visibleControl(controls, QAccessible::Button, keep) &&
                     TestSupport::visibleControl(controls, QAccessible::Button, repair),
                 "the language confirmation must offer cancel, keep and repair");
        const auto message = confirm.message();
        QVERIFY2(
            message.contains(SingerChangeDialog::tr(
                                 "Repairing clears the edited pronunciation of %L1 note(s).")
                                 .arg(2)),
            qPrintable(QStringLiteral("Repair must warn about both edited pronunciations: %1")
                           .arg(message)));
        QVERIFY2(
            message.contains(
                SingerChangeDialog::tr("Keeping languages clears the edited pronunciation of %L1 note(s).")
                    .arg(1)),
            qPrintable(
                QStringLiteral("Keep must only warn about the rerouted note: %1").arg(message)));
        if (bump == QStringLiteral("confirm"))
            bumpRevision();
        const auto choice = answer == QStringLiteral("cancel")
                                ? cancel
                                : (answer == QStringLiteral("keep") ? keep : repair);
        // Observe the command after its button handler and before QtTest drains inference events.
        connect(&confirm, &MessageDialog::buttonChosen, &toolbar, verifyAnswer,
                Qt::SingleShotConnection);
        QVERIFY(TestSupport::clickDialogButton(confirm, choice));
    });
    const auto choose = [&](const QString &text) {
        TestSupport::ClipBar::click(toolbar, combo);
        const auto title = singer.displayName(UiLanguageManager::currentBcp47Candidates());
        TestSupport::choosePopupSubmenuAction(title, text);
    };
    choose(entry == QStringLiteral("preset") ? saved->name
                                              : SingerMenuActions::tr("Manage mix presets..."));
    QTRY_VERIFY2(answered && (!openConfirmation || !openConfirmation->isVisible()),
                 "the language confirmation must open and close through its buttons");
    if (QTest::currentTestFailed() || answer == QStringLiteral("cancel") ||
        bump != QStringLiteral("none"))
        return;
    QVERIFY(runtime.history().undo(commandContext()));
    // Undo restores the edited words. The restored singer regenerates the original pronunciation.
    drain();
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), beforeModel);
    QVERIFY(!historyManager->canUndo());
}
