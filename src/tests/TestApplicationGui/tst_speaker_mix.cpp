#include "tst_application_gui.h"
#include "../TestSupport/QuickClipToolbar.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/SpeakerMixPreset/SpeakerMixPresetStore.h"
#include "UI/Dialogs/SpeakerMix/SingerChangeDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixBar.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixList.h"
#include "UI/Controls/SingerMenuActions.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Views/ClipEditor/ToolBar/ClipEditorToolBarView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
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

#include <QJsonArray>
#include <QSignalSpy>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QScopeGuard>
#include <QQuickWindow>
#include <QWindow>
#include <QPointer>
#include <QTemporaryDir>
#include <QEvent>
#include <QImage>
#include <QtTest/QTest>

#include <lite/GUI/Theme/ThemeManager.h>

namespace {
    QJsonArray savedPresets() {
        QJsonArray result;
        for (const auto &preset : SpeakerMixPresetStore::allPresets())
            result.append(preset.toJson());
        return result;
    }


}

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
    TestSupport::showQuickEditorWindow(host, {1100, clipTarget ? 48 : 400});
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 10000);
    const auto title = singer.displayName(UiLanguageManager::currentBcp47Candidates());
    const auto followTrackLabel = QCoreApplication::translate("TwoLevelComboBox", "Follow Track");
    historyManager->reset();
    if (clipTarget) {
        QTRY_VERIFY(combo->isVisible() && combo->isEnabled());
        QVERIFY(combo->property("text").toString().startsWith(followTrackLabel + " ("));
    } else {
        QQuickItem *field = nullptr;
        QTRY_VERIFY((field = TestSupport::sidebarControl(sidebar, 0, QStringLiteral("cbSinger"))) &&
                    field->isVisible() && field->isEnabled());
        auto *hint = sidebar->rootObject()->findChild<QObject *>(QStringLiteral("trackSingerHint"));
        auto *menu = sidebar->rootObject()->findChild<QObject *>(QStringLiteral("trackSingerMenu"));
        QVERIFY(hint && menu);
        const auto before = runtime.documentVersion();
        const auto away = sidebar->rootObject()->mapToScene(QPointF(1, 1)).toPoint();
        TestSupport::hoverWindowAtGlobal(host, host.mapToGlobal(away));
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
            auto *list = dialog.findChild<SpeakerMixList *>();
            QVERIFY(list);
            QCOMPARE(list->getValues(), QVector<int>({30, 70}));
            QVERIFY(SpeakerMixInput::complete(dialog, true));
            inspected = true;
        });
        choose(QCoreApplication::translate(clipTarget ? "ClipEditorToolBarViewPrivate"
                                                      : "TrackControlView",
                                           "Manage mix presets..."));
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
        const PackageInfo package(singer.packageId(), singer.packageVersion(), {}, {}, {}, {}, {},
                                  {}, {onlySpeaker});
        commands->setItems({package});
        TestSupport::ClipBar::click(*toolbar, combo);
        QQuickItem *entry = nullptr;
        QTRY_VERIFY(entry = TestSupport::popupControl(QStringLiteral("quickMenuAction"), title));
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
    const auto translated = [](const char *text) {
        return QCoreApplication::translate("ClipEditorToolBarViewPrivate", text);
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
    choose(entry == QStringLiteral("preset") ? saved->name : translated("Manage mix presets..."));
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

void ApplicationGuiTests::speakerMixSelectionAndDrag_data() {
    QTest::addColumn<bool>("accept");
    QTest::newRow("accept-edited-mix") << true;
    QTest::newRow("cancel-edited-mix") << false;
}

void ApplicationGuiTests::speakerMixModifierDragPreservesGroupRatios() {
    QQuickWindow window;
    SpeakerMixBar bar(window.contentItem());
    bar.setValues({20, 30, 50});
    window.resize(402, 40);
    bar.setSize(window.size());
    window.show();
    window.requestActivate();
    QTRY_VERIFY(window.isActive());
    const auto before = context->m_coreRuntime->documentVersion();
    QSignalSpy changed(&bar, &SpeakerMixBar::valuesChanged);
    const QPoint divider(bar.width() / 2, bar.height() / 2);
    const QPoint destination(1 + qRound((bar.width() - 2) * 0.75), divider.y());
    const auto release = qScopeGuard(
        [&] { QTest::mouseRelease(&window, Qt::LeftButton, Qt::AltModifier, destination); });
    QTest::mousePress(&window, Qt::LeftButton, Qt::AltModifier, divider);
    QMouseEvent move(QEvent::MouseMove, QPointF(destination), QPointF(window.mapToGlobal(destination)),
                     Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
    QApplication::sendEvent(&window, &move);
    QVERIFY(!changed.isEmpty());
    QCOMPARE(bar.getValues(), QVector<int>({30, 45, 25}));
    QCOMPARE(changed.last().first().value<QVector<double>>(), QVector<double>({30, 45, 25}));
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::speakerMixSelectionAndDrag() {
    QFETCH(bool, accept);
    using namespace SpeakerMixModel;
    const SingerInfo singer(
        {QStringLiteral("mix-test"), QStringLiteral("gui-tests"), QVersionNumber(1, 0)},
        QStringLiteral("Mix Test"),
        {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
         SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm")),
         SpeakerInfo(QStringLiteral("air"), QStringLiteral("Air"))});
    const auto before = context->m_coreRuntime->documentVersion();
    const auto presets = savedPresets();
    SpeakerMixDialog dialog(singer, {});
    auto *theme = ThemeManager::instance();
    const auto originalTheme = theme->currentThemeId();
    const auto restoreTheme = qScopeGuard([&] {
        if (accept)
            QVERIFY(theme->applyTheme(originalTheme));
    });
    auto *list = dialog.findChild<SpeakerMixList *>();
    auto *air = SpeakerMixInput::item(dialog, QStringLiteral("mixTag-air"));
    QVERIFY(list);
    QVERIFY(air);
    auto *bar = list->getMixBar();
    QVERIFY(bar && bar->window() == &dialog);
    QSignalSpy finished(&dialog, &QuickFormDialog::finished);
    QSignalSpy valuesChanged(bar, &SpeakerMixBar::valuesChanged);
    dialog.show();
    dialog.requestActivate();
    QTRY_VERIFY(dialog.isActive());
    QVERIFY(air->isVisible() && bar->isVisible());
    QVERIFY(air->property("selected").toBool());

    SpeakerMixInput::click(dialog, air->objectName());
    QVERIFY(!air->property("selected").toBool());
    QCOMPARE(list->getLabels(),
             QVector<QString>({QStringLiteral("bright"), QStringLiteral("warm")}));
    // Removing a source preserves the remaining 34:33 ratio.
    QCOMPARE(list->getValues(), QVector<int>({51, 49}));
    const QPoint divider(1 + qRound((bar->width() - 2) * bar->getDoubleValues().first() / 100.0),
                         bar->height() / 2);
    const QPoint destination(1 + qRound((bar->width() - 2) * 0.70), divider.y());
    QTest::mousePress(&dialog, Qt::LeftButton, Qt::NoModifier, bar->mapToScene(divider).toPoint());
    QTest::mouseMove(&dialog, bar->mapToScene(destination).toPoint());
    QTest::mouseRelease(&dialog, Qt::LeftButton, Qt::NoModifier,
                        bar->mapToScene(destination).toPoint());
    QVERIFY(!valuesChanged.isEmpty());
    QCOMPARE(bar->getValues(), QVector<int>({70, 30}));
    QCOMPARE(list->getValues(), QVector<int>({70, 30}));

    if (accept) {
        const auto labels = list->getLabels();
        const auto weights = bar->getDoubleValues();
        const auto notifications = valuesChanged.size();
        QImage previousFrame;
        for (const auto &id : {QStringLiteral("lite-light"), QStringLiteral("lite-dark")}) {
            QVERIFY(theme->applyTheme(id));
            QTRY_COMPARE(bar->property("trackColor").value<QColor>().rgba(),
                         theme->semanticColor(QStringLiteral("speakerMix.track")).rgba());
            QCOMPARE(bar->property("segmentTextColor").value<QColor>().rgba(),
                     theme->semanticColor(QStringLiteral("speakerMix.segmentText")).rgba());
            QCOMPARE(bar->property("dividerColor").value<QColor>().rgba(),
                     theme->semanticColor(QStringLiteral("speakerMix.divider")).rgba());
            QCOMPARE(bar->property("dividerDraggingColor").value<QColor>().rgba(),
                     theme->semanticColor(QStringLiteral("speakerMix.dividerDragging")).rgba());
            const auto frame = TestSupport::grabQuickItem(dialog, *bar);
            QVERIFY(!frame.isNull());
            if (!previousFrame.isNull())
                QVERIFY(frame != previousFrame);
            previousFrame = frame;
            QCOMPARE(list->getLabels(), labels);
            QCOMPARE(bar->getDoubleValues(), weights);
            QCOMPARE(valuesChanged.size(), notifications);
        }

        auto *field = SpeakerMixInput::item(dialog, QStringLiteral("mixBoundaryInput-warm"));
        auto *boundary = SpeakerMixInput::item(dialog, QStringLiteral("mixBoundary-warm"));
        QVERIFY(field && boundary);
        const auto editBoundary = [&](const QString &text, Qt::Key key, bool pasteFromMenu = false) {
            boundary->forceActiveFocus();
            QTest::keyClick(&dialog, Qt::Key_Return);
            QVERIFY(field->hasActiveFocus());
            if (!text.isEmpty()) {
                QGuiApplication::clipboard()->setText(text);
                if (pasteFromMenu) {
                    TestSupport::clickTextEditAction(
                        *field, QCoreApplication::translate("QLineEdit", "&Paste").remove(u'&'));
                    QTRY_VERIFY(field->hasActiveFocus());
                } else {
                    QTest::keySequence(&dialog, QKeySequence::Paste);
                }
            }
            QTest::keyClick(&dialog, key);
            QVERIFY(!field->isVisible());
        };
        const QVector<double> preciseWeights{43.125, 56.875};
        editBoundary(QLocale().toString(preciseWeights.first(), 'f', 3), Qt::Key_Return, true);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary({}, Qt::Key_Return);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary(QStringLiteral("85"), Qt::Key_Escape);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        editBoundary(QStringLiteral("invalid"), Qt::Key_Return);
        QCOMPARE(bar->getDoubleValues(), preciseWeights);
        QVERIFY(SpeakerMixInput::complete(dialog, true));
    } else {
        QVERIFY(SpeakerMixInput::complete(dialog, false));
    }
    QCOMPARE(finished.size(), 1);
    QCOMPARE(finished.first().first().toInt(),
             accept ? QuickFormDialog::Accepted : QuickFormDialog::Rejected);
    QVERIFY(!dialog.isVisible());
    if (accept) {
        const auto result = dialog.speakerMixData();
        QCOMPARE(result.mode, SingerSourceMode::FixedMix);
        QCOMPARE(result.sources.size(), 2);
        QCOMPARE(result.sources[0].speaker.id(), QStringLiteral("bright"));
        QCOMPARE(result.sources[1].speaker.id(), QStringLiteral("warm"));
        QCOMPARE(result.fixedWeights, QVector<double>{0.43125});
    } else {
        QCOMPARE(dialog.speakerMixData(), SpeakerMixData{});
    }
    QCOMPARE(savedPresets(), presets);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::speakerMixPresetsFollowSaveSelectAndDeleteInputs() {
    const SingerInfo singer(
        {QStringLiteral("preset-test"), QStringLiteral("gui-tests"), QVersionNumber(1, 0)},
        QStringLiteral("Preset Test"),
        {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
         SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm")),
         SpeakerInfo(QStringLiteral("air"), QStringLiteral("Air"))});
    const auto before = context->m_coreRuntime->documentVersion();
    const auto originalPresets = savedPresets();
    QString savedId;
    const auto cleanup = qScopeGuard([&] {
        if (!savedId.isEmpty())
            SpeakerMixPresetStore::deletePreset(savedId);
    });
    SpeakerMixDialog dialog(singer, {});
    const auto show = [](SpeakerMixDialog &window) {
        window.resize(580, 460);
        window.show();
        window.requestActivate();
        return QTest::qWaitForWindowFocused(&window);
    };
    QVERIFY(show(dialog));
    const auto saveAs = [&](bool accepted) {
        SpeakerMixInput::click(dialog, QStringLiteral("mixSave"));
        QPointer<QQuickWindow> window;
        QTRY_VERIFY((window = SpeakerMixInput::prompt(dialog)) && window->isActive() &&
                    window->activeFocusItem() &&
                    window->activeFocusItem()->objectName() == QStringLiteral("mixPresetName"));
        QCOMPARE(window->transientParent(), &dialog);
        QVERIFY(!dialog.okEnabled() && !dialog.cancelEnabled());
        for (const auto letter : QByteArrayLiteral("Saved GUI mix"))
            QTest::keyClick(window, letter);
        QTest::keyClick(window, accepted ? Qt::Key_Return : Qt::Key_Escape);
        QTRY_VERIFY((!window || !window->isVisible()) && QGuiApplication::focusWindow() == &dialog &&
                    dialog.okEnabled() && dialog.cancelEnabled());
        QTRY_VERIFY(SpeakerMixInput::item(dialog, QStringLiteral("mixSave"))->hasActiveFocus());
    };
    saveAs(false);
    QCOMPARE(savedPresets(), originalPresets);
    saveAs(true);
    const auto saved =
        SpeakerMixPresetStore::findPresetByName(singer, QStringLiteral("Saved GUI mix"));
    QVERIFY(saved);
    savedId = saved->id;
    QCOMPARE(saved->sources.size(), 3);
    QCOMPARE(dialog.presetNames().value(dialog.presetIndex()), saved->name);

    SpeakerMixInput::click(dialog, QStringLiteral("mixTag-air"));
    QVERIFY(SpeakerMixInput::complete(dialog, true));
    const auto edited = dialog.speakerMixData();
    QCOMPARE(edited.sourcePresetId, savedId);
    QVERIFY(edited.sourcePresetDirty);
    QCOMPARE(edited.sources.size(), 2);

    SpeakerMixDialog reopened(singer, edited);
    QVERIFY(show(reopened));
    auto *list = reopened.findChild<SpeakerMixList *>();
    auto *presets = SpeakerMixInput::item(reopened, QStringLiteral("mixPresets"));
    QVERIFY(list && presets);
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    const auto choose = [&](Qt::Key key) {
        // QTest sends clicks directly to the window, bypassing native activation.
        QTRY_COMPARE(QGuiApplication::focusWindow(), &reopened);
        SpeakerMixInput::click(reopened, QStringLiteral("mixPresets"));
        auto *popup = presets->property("popup").value<QObject *>();
        QVERIFY(popup);
        QTRY_VERIFY2(popup->property("opened").toBool() &&
                         QGuiApplication::focusWindow() == &reopened && presets->hasActiveFocus(),
                     qPrintable(QStringLiteral("key %1, popup visible %2, opened %3, window focused %4, "
                                               "choice focused %5")
                                    .arg(key)
                                    .arg(popup->property("visible").toBool())
                                    .arg(popup->property("opened").toBool())
                                    .arg(QGuiApplication::focusWindow() == &reopened)
                                    .arg(presets->hasActiveFocus())));
        QTest::keyClick(&reopened, key);
        QTest::keyClick(&reopened, Qt::Key_Return);
        QTRY_VERIFY(!popup->property("visible").toBool());
    };
    choose(Qt::Key_Home);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(reopened.presetIndex(), 0);
    choose(Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    QCOMPARE(list->getLabels().size(), 3);
    QCOMPARE(list->getValues(), QVector<int>({34, 33, 33}));

    QWindow otherProject;
    otherProject.setFlag(Qt::WindowDoesNotAcceptFocus);
    otherProject.show();
    QVERIFY(QTest::qWaitForWindowExposed(&otherProject));
    reopened.requestActivate();
    const auto confirmAction = [&](const QString &action, bool accepted) {
        SpeakerMixInput::click(reopened, QStringLiteral("mixMore"));
        SpeakerMixInput::click(reopened, action);
        QPointer<QQuickWindow> prompt;
        QTRY_VERIFY((prompt = SpeakerMixInput::prompt(reopened)) &&
                    QGuiApplication::focusWindow() == prompt && prompt->activeFocusItem() &&
                    prompt->activeFocusItem()->objectName() == QStringLiteral("mixPromptAccept"));
        QCOMPARE(WindowDialogs::blockingWindow(reopened), prompt.data());
        QVERIFY(!WindowDialogs::blocks(otherProject));
        if (accepted && action == QStringLiteral("mixInitialize"))
            QTest::keyClick(prompt, Qt::Key_Return);
        else
            SpeakerMixInput::click(reopened, accepted ? QStringLiteral("mixPromptAccept")
                                                      : QStringLiteral("mixPromptCancel"));
        QTRY_VERIFY((!prompt || !prompt->isVisible()) && reopened.isActive() &&
                    reopened.okEnabled() && reopened.cancelEnabled());
        QVERIFY(!WindowDialogs::blocks(reopened));
    };
    SpeakerMixInput::click(reopened, QStringLiteral("mixInvert"));
    QCOMPARE(list->getLabels().size(), 1);
    const auto onlySource = list->getLabels().first();
    const auto tagName = QStringLiteral("mixTag-") + onlySource;
    auto *tag = SpeakerMixInput::item(reopened, tagName);
    QVERIFY(tag && tag->property("selected").toBool());
    SpeakerMixInput::click(reopened, tagName);
    QVERIFY(tag->property("selected").toBool());
    QCOMPARE(list->getLabels(), QVector<QString>{onlySource});
    SpeakerMixInput::click(reopened, QStringLiteral("mixAll"));
    QCOMPARE(list->getLabels().size(), singer.speakers().size());
    SpeakerMixInput::click(reopened, QStringLiteral("mixInvert"));
    QCOMPARE(list->getLabels().size(), 1);
    const auto beforeReset = list->getLabels();
    confirmAction(QStringLiteral("mixInitialize"), false);
    QCOMPARE(list->getLabels(), beforeReset);
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixInitialize"), true);
    QCOMPARE(reopened.presetIndex(), 0);
    QCOMPARE(list->getLabels(), QVector<QString>({QStringLiteral("bright"), QStringLiteral("warm"),
                                                  QStringLiteral("air")}));
    QCOMPARE(list->getValues(), QVector<int>({34, 33, 33}));
    QVERIFY(SpeakerMixPresetStore::findPreset(savedId));
    choose(Qt::Key_End);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixDelete"), false);
    QVERIFY(SpeakerMixPresetStore::findPreset(savedId));
    QCOMPARE(presets->property("displayText").toString(), saved->name);
    confirmAction(QStringLiteral("mixDelete"), true);
    QVERIFY(!SpeakerMixPresetStore::findPreset(savedId));
    QCOMPARE(reopened.presetIndex(), 0);
    QCOMPARE(savedPresets(), originalPresets);
    QCOMPARE(context->m_coreRuntime->documentVersion(), before);
    QVERIFY(!historyManager->canUndo());
}
