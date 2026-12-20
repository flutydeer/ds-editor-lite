#include "tst_application_gui.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include "TestSupport/PointerInput.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/Common/ClipTitleInlineEdit.h"
#include "UI/Views/Common/EditorItemGeometry.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest/QTest>

void ApplicationGuiTests::trackClipTitleRenamesInline() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;

    Automation::TrackDraftDto trackDraft;
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Original phrase");
    clipDraft.properties.start = 480;
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));

    const auto clipId = (*context->m_appModel->tracks().first()->clips().begin())->id();
    const auto clipName = [this, clipId] {
        const auto *clip = context->m_appModel->findClipById(clipId);
        return clip ? clip->name() : QString();
    };

    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1400, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    // Native window systems may constrain the requested window size to the
    // screen, so the click points are checked against the real canvas below
    // instead of requiring a desktop width.
    QTRY_VERIFY(editor.isVisible() && canvas->isVisible());
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();
    const auto before = runtime.documentVersion();

    // The editor hugs the name: a floor so a short name stays typable, a
    // ceiling so a long one cannot span a long clip, and no wider than the
    // band unless that band is too narrow to type in at all.
    const auto editorFont = canvas->canvasFont();
    const auto wideName = QString(200, QLatin1Char('W'));
    QCOMPARE(ClipTitleInlineEdit::editorWidthFor(QString(), editorFont, 1000),
             ClipTitleInlineEdit::minimumEditorWidth);
    QCOMPARE(ClipTitleInlineEdit::editorWidthFor(wideName, editorFont, 1000),
             ClipTitleInlineEdit::maximumEditorWidth);
    QCOMPARE(ClipTitleInlineEdit::editorWidthFor(wideName, editorFont, 150), 150);
    QCOMPARE(ClipTitleInlineEdit::editorWidthFor(wideName, editorFont, 40),
             ClipTitleInlineEdit::minimumEditorWidth);

    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    // A full-height clip owns a title band at its top and nothing else does.
    QVERIFY(!item->titleBounds().isEmpty());
    QVERIFY(item->bounds().contains(item->titleBounds().center()));
    QVERIFY(!item->titleBounds().contains(item->bounds().center()));

    const auto titlePoint = item->titleBounds().center().toPoint();
    const auto bodyPoint = item->bounds().center().toPoint();
    QVERIFY(canvas->boundingRect().toRect().contains(titlePoint));
    QVERIFY(canvas->boundingRect().toRect().contains(bodyPoint));

    // The body keeps the existing gesture: navigating to the clip editor is a
    // no-op without a registered window, so the assertion is that no rename
    // opened there.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, bodyPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, bodyPoint);
    QVERIFY(!item->isTitleEditing());
    QCOMPARE(clipName(), clipDraft.properties.name);
    QCOMPARE(runtime.documentVersion(), before);

    // Double clicking the band opens the editor on the current name, selected.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    auto *lineEdit = TestSupport::trackTitleField(canvas);
    QCOMPARE(lineEdit->property("text").toString(), clipDraft.properties.name);
    QVERIFY(!lineEdit->property("selectedText").toString().isEmpty());
    QTRY_VERIFY(item->isTitleEditing());
    auto *overlay = canvas->findChild<QuickInlineTextEdit *>();
    QVERIFY(overlay && overlay->isEditing());
    // The anchor is the title band, not the whole clip.
    QVERIFY(lineEdit->y() <= 2);
    QVERIFY(lineEdit->height() >= EditorItemGeometry::clipTitleHeight / 2);
    // ... and its width follows the text inside the two bounds.
    QVERIFY(lineEdit->width() >= ClipTitleInlineEdit::minimumEditorWidth);
    QVERIFY(lineEdit->width() <= ClipTitleInlineEdit::maximumEditorWidth);
    // Emptying the field shrinks it to the floor, and typing grows it again.
    QTest::keySequence(canvas->window(), QKeySequence::SelectAll);
    QTest::keyClick(canvas->window(), Qt::Key_Delete);
    QCOMPARE(lineEdit->width(), ClipTitleInlineEdit::minimumEditorWidth);
    TestSupport::typeTrackText(*canvas, QString(200, QLatin1Char('W')));
    QVERIFY(lineEdit->width() > ClipTitleInlineEdit::minimumEditorWidth);
    QVERIFY(lineEdit->width() <= ClipTitleInlineEdit::maximumEditorWidth);

    // Esc drops the text and leaves no action behind.
    TestSupport::typeTrackText(*canvas, QStringLiteral("Discarded"));
    QTest::keyClick(canvas->window(), Qt::Key_Escape);
    QCOMPARE(clipName(), clipDraft.properties.name);
    QTRY_VERIFY(!item->isTitleEditing());
    QCOMPARE(runtime.documentVersion(), before);
    QVERIFY(!historyManager->canUndo());

    // Enter commits exactly one undoable rename, like the toolbar does.
    const auto beforeEnter = runtime.documentVersion();
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Edited phrase"));
    QTest::keyClick(canvas->window(), Qt::Key_Return);
    QTRY_COMPARE(clipName(), QStringLiteral("Edited phrase"));
    QCOMPARE(runtime.documentVersion().revision, beforeEnter.revision + 1);
    QVERIFY(historyManager->canUndo());
    historyManager->undo();
    QTRY_COMPARE(clipName(), clipDraft.properties.name);
    QVERIFY(!historyManager->canUndo());

    // Trimming down to the same text must not produce an action.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    TestSupport::typeTrackText(*canvas, QStringLiteral("  ") + clipDraft.properties.name + "  ");
    QTest::keyClick(canvas->window(), Qt::Key_Return);
    QTRY_VERIFY(!item->isTitleEditing());
    QCOMPARE(clipName(), clipDraft.properties.name);
    QVERIFY(!historyManager->canUndo());

    // Switching windows commits even an empty name. Returning must not focus a hidden field.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    QTest::keySequence(canvas->window(), QKeySequence::SelectAll);
    QTest::keyClick(canvas->window(), Qt::Key_Delete);
    {
        QQuickWindow other;
        TestSupport::showQuickEditorWindow(other, editor.size());
        QTRY_COMPARE(clipName(), QString());
    }
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive());
    const auto *closedField = TestSupport::trackTitleField(canvas);
    QVERIFY(!closedField || (!closedField->isVisible() && !closedField->hasActiveFocus()));
    historyManager->undo();
    QTRY_COMPARE(clipName(), clipDraft.properties.name);
    historyManager->reset();

    // Zooming the canvas is an external event: it commits and closes.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Zoomed phrase"));
    QVERIFY(canvas->setViewScale(1.0, 1.2));
    QTRY_COMPARE(clipName(), QStringLiteral("Zoomed phrase"));
    QTRY_VERIFY(!item->isTitleEditing());
    historyManager->undo();
    QTRY_COMPARE(clipName(), clipDraft.properties.name);

    // Vertically shrunk far enough, the title is centred over the body and the
    // band no longer claims any double click.
    QVERIFY(canvas->setViewScale(1.0, 0.6));
    QCoreApplication::processEvents();
    QVERIFY(item->titleBounds().isEmpty());
    const auto narrowPoint = item->bounds().center().toPoint();
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, narrowPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, narrowPoint);
    QVERIFY(!item->isTitleEditing());
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    QCoreApplication::processEvents();

    // Deleting the target closes the editor instead of writing a name into a
    // clip that is gone.
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Removed phrase"));
    trackController->onRemoveClips({clipId});
    QTRY_VERIFY(!overlay->isEditing());
    QVERIFY(!context->m_appModel->findClipById(clipId));

    // Replacing the document drops the session: the ids of the new generation
    // may collide, and the old text must never land there.
    Automation::TrackDraftDto freshTrack;
    Automation::ClipDraftDto freshClip;
    freshClip.type = Automation::ClipDraftDto::Type::Singing;
    freshClip.properties.name = QStringLiteral("Fresh phrase");
    freshClip.properties.start = 480;
    freshClip.properties.length = 960;
    freshClip.properties.clipLen = 960;
    freshTrack.clips.append(freshClip);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, freshTrack));
    QCoreApplication::processEvents();
    int freshClipId = -1;
    for (const auto *track : context->m_appModel->tracks())
        for (const auto *clip : track->clips())
            if (clip->name() == QStringLiteral("Fresh phrase"))
                freshClipId = clip->id();
    QVERIFY(freshClipId >= 0);
    item = TestSupport::trackClip(editor, freshClipId);
    QVERIFY(item);
    const auto freshPoint = item->titleBounds().center().toPoint();
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, freshPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, freshPoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Stale phrase"));

    auto replacement = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    Automation::TrackDraftDto replacementTrack;
    Automation::ClipDraftDto replacementClip;
    replacementClip.type = Automation::ClipDraftDto::Type::Singing;
    replacementClip.properties.name = QStringLiteral("Replacement");
    replacementClip.properties.start = 0;
    replacementClip.properties.length = 480;
    replacementClip.properties.clipLen = 480;
    replacementTrack.clips.append(replacementClip);
    replacement.tracks = {replacementTrack};
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), replacement));
    QTRY_VERIFY(!overlay->isEditing());
    const auto *replacementTracks = context->m_appModel->tracks().first();
    QVERIFY(replacementTracks && replacementTracks->clips().count() > 0);
    QCOMPARE((*replacementTracks->clips().begin())->name(), QStringLiteral("Replacement"));
}

void ApplicationGuiTests::trackClipTitleEndsOnTrackInsert() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;

    Automation::TrackDraftDto trackDraft;
    Automation::ClipDraftDto clipDraft;
    clipDraft.type = Automation::ClipDraftDto::Type::Singing;
    clipDraft.properties.name = QStringLiteral("Original phrase");
    clipDraft.properties.start = 480;
    clipDraft.properties.length = 1920;
    clipDraft.properties.clipLen = 1920;
    trackDraft.clips.append(clipDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));

    const auto clipId = (*context->m_appModel->tracks().first()->clips().begin())->id();
    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1400, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    // Native window systems may constrain the requested window size to the
    // screen, so the click point is checked against the real canvas instead of
    // requiring a desktop width.
    QTRY_VERIFY(editor.isVisible() && canvas->isVisible());
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();
    historyManager->reset();

    auto item = TestSupport::trackClip(editor, clipId);
    QVERIFY(item);
    const auto titlePoint = item->titleBounds().center().toPoint();
    QVERIFY(canvas->boundingRect().toRect().contains(titlePoint));
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    auto *overlay = canvas->findChild<QuickInlineTextEdit *>();
    QVERIFY(overlay && overlay->isEditing());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Stale phrase"));

    // Inserting a track above moves the clip to another row, so the anchor the
    // editor was opened on no longer belongs to it: the session has to end.
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, Automation::TrackDraftDto{}));
    QTRY_VERIFY(!overlay->isEditing());

    // Reordering does the same thing without inserting anything.
    const auto movedPoint =
        item->titleBounds().center().toPoint();
    QVERIFY(canvas->boundingRect().toRect().contains(movedPoint));
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, movedPoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, movedPoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    QVERIFY(overlay->isEditing());
    trackController->onMoveTrack(1, 0);
    QTRY_VERIFY(!overlay->isEditing());
}

void ApplicationGuiTests::trackClipTitleSurvivesUnrelatedClipUpdates() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;

    Automation::TrackDraftDto trackDraft;
    Automation::ClipDraftDto editedDraft;
    editedDraft.type = Automation::ClipDraftDto::Type::Singing;
    editedDraft.properties.name = QStringLiteral("Edited phrase");
    editedDraft.properties.start = 480;
    editedDraft.properties.length = 1920;
    editedDraft.properties.clipLen = 1920;
    trackDraft.clips.append(editedDraft);

    Automation::ClipDraftDto otherDraft;
    otherDraft.type = Automation::ClipDraftDto::Type::Singing;
    otherDraft.properties.name = QStringLiteral("Other phrase");
    otherDraft.properties.start = 2880;
    otherDraft.properties.length = 1920;
    otherDraft.properties.clipLen = 1920;
    trackDraft.clips.append(otherDraft);
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, trackDraft));

    int editedId = -1;
    int otherId = -1;
    for (const auto *clip : context->m_appModel->tracks().first()->clips()) {
        if (clip->name() == QStringLiteral("Edited phrase"))
            editedId = clip->id();
        else if (clip->name() == QStringLiteral("Other phrase"))
            otherId = clip->id();
    }
    QVERIFY(editedId >= 0);
    QVERIFY(otherId >= 0);

    auto *canvas = editor.editor().canvas();
    QVERIFY(canvas);
    editor.resize(1400, 560);

    editor.show();
    editor.requestActivate();
    canvas->forceActiveFocus();
    QTRY_VERIFY(editor.isVisible() && canvas->isVisible());
    QVERIFY(canvas->setViewScale(1.0, 1.0));
    TestSupport::setTrackStart(canvas, 0);
    QCoreApplication::processEvents();

    auto item = TestSupport::trackClip(editor, editedId);
    QVERIFY(item);
    const auto titlePoint = item->titleBounds().center().toPoint();
    QVERIFY(canvas->boundingRect().toRect().contains(titlePoint));
    TestSupport::trackMouseDClick(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    TestSupport::trackMouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, titlePoint);
    QTRY_VERIFY(TestSupport::trackTitleField(canvas) && TestSupport::trackTitleField(canvas)->hasActiveFocus());
    auto *overlay = canvas->findChild<QuickInlineTextEdit *>();
    QVERIFY(overlay && overlay->isEditing());
    TestSupport::typeTrackText(*canvas, QStringLiteral("Still typing"));

    // Another clip updating under the open editor - an audio decode finishing,
    // for example - must not commit the name the user is still typing.
    const auto *otherClip = context->m_appModel->findClipById(otherId);
    QVERIFY(otherClip);
    auto otherProperties = Clip::ClipCommonProperties(*otherClip);
    otherProperties.name = QStringLiteral("Other phrase updated");
    trackController->onClipPropertyChanged(otherProperties);
    QCOMPARE(context->m_appModel->findClipById(otherId)->name(),
             QStringLiteral("Other phrase updated"));
    QVERIFY(overlay->isEditing());
    QCOMPARE(context->m_appModel->findClipById(editedId)->name(),
             QStringLiteral("Edited phrase"));

    // The rename itself still commits, once, on Enter.
    QTest::keyClick(canvas->window(), Qt::Key_Return);
    QTRY_COMPARE(context->m_appModel->findClipById(editedId)->name(),
                 QStringLiteral("Still typing"));
    QTRY_VERIFY(!overlay->isEditing());
}
