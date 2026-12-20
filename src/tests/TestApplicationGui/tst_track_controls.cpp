#include "tst_application_gui.h"
#include "UI/Views/Common/TimelineItem.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/TrackController.h"
#include "Model/AppOptions/AppOptions.h"
#include "UI/Views/TrackEditor/TrackControlView.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TrackListHeaderView.h"
#include <QQuickWindow>
#include "UI/Views/TrackEditor/TrackListView.h"
#include "../TestSupport/QuickTrackSidebar.h"
#include "../TestSupport/QuickTrackCanvas.h"
#include "../TestSupport/GuiAppFixture.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>

#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QPixmap>
#include <QKeySequence>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QScreen>
#include <QTimer>
#include <QWindow>
#include <QWheelEvent>
#include <QtMath>
#include <QtTest/QTest>

void ApplicationGuiTests::trackHeaderAndInfoLaneWheelsKeepTheCanvasAligned_data() {
    QTest::addColumn<QString>("origin");
    QTest::newRow("track-header") << QStringLiteral("header");
    QTest::newRow("track-index") << QStringLiteral("index");
    QTest::newRow("track-meter") << QStringLiteral("level");
    QTest::newRow("tempo-lane") << QStringLiteral("tempo");
    QTest::newRow("time-signature-lane") << QStringLiteral("meter");
}

void ApplicationGuiTests::trackHeaderAndInfoLaneWheelsKeepTheCanvasAligned() {
    QFETCH(QString, origin);
    auto &runtime = *context->m_coreRuntime;
    TestSupport::TrackEditorWindow editor;
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    auto documentDraft = Automation::DocumentAutomationFacade::newDocumentDraft(false);
    for (int index = 0; index < 12; ++index) {
        Automation::TrackDraftDto draft;
        draft.name = QStringLiteral("Track %1").arg(index + 1);
        documentDraft.tracks.append(draft);
    }
    QVERIFY(runtime.documents().commitNewDocument(commandContext(), documentDraft));
    auto *canvas = editor.editor().canvas();
    auto *headers = editor.editor().trackList();
    QVERIFY(canvas && headers);

    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive());
    QVERIFY(editor.editor().setViewScale(1.0, 1.0));
    QVERIFY(editor.editor().centerAt(9600, 5));
    const auto headerInput = origin != QStringLiteral("tempo") && origin != QStringLiteral("meter");
    QQuickItem *target = headers->rootObject();
    if (origin == QStringLiteral("tempo"))
        target = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneView"));
    else if (origin == QStringLiteral("meter"))
        target = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneView"));
    QVERIFY(target && target->isVisible());
    historyManager->reset();
    const auto document = runtime.documentVersion();
    const auto model = TestSupport::projectSnapshot(*context->m_appModel);
    const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers) {
        auto position = target->boundingRect().center();
        if (origin == QStringLiteral("index"))
            position.setX(12);
        if (origin == QStringLiteral("level"))
            position.setX(target->width() - 6);
        QWheelEvent event(target->mapToScene(position), target->mapToGlobal(position), {}, {0, delta},
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&editor, &event);
    };
    const auto beforeScroll = editor.editor().viewState();
    const auto aligned = [headers, canvas] {
        return qRound(headers->scrollOffset()) == qRound(canvas->scrollOffset().y());
    };
    wheel(-120, Qt::NoModifier);
    QTRY_VERIFY(editor.editor().viewState().centerTrackIndex > beforeScroll.centerTrackIndex &&
                aligned());
    QCOMPARE(editor.editor().viewState().verticalScale, beforeScroll.verticalScale);
    const auto beforeScale = editor.editor().viewState();
    const auto rowHeight = headers->rowRect(0).height();
    wheel(120, Qt::AltModifier);
    QTRY_VERIFY(editor.editor().viewState().verticalScale > beforeScale.verticalScale &&
                headers->rowRect(0).height() > rowHeight && aligned());
    if (origin == QStringLiteral("header")) {
        const auto singerHasVisibility = [&](bool visible) {
            const auto *viewport = headers->rootObject();
            const auto center = viewport->boundingRect().center();
            const int index = headers->rowAt(center);
            const auto *row = TestSupport::sidebarRow(headers, index);
            if (!row || !row->contains(row->mapFromItem(viewport, center)))
                return false;
            const auto *singer =
                TestSupport::sidebarControl(headers, index, QStringLiteral("cbSinger"));
            const auto top = row->mapToItem(viewport, QPointF()).y();
            return singer && singer->isVisible() == visible &&
                   qAbs(top - headers->rowRect(index).top()) < 0.5;
        };
        // ListView can lay out the new center row after the canvas has updated its scale.
        QTRY_VERIFY(singerHasVisibility(true));
        wheel(-240, Qt::AltModifier);
        QTRY_VERIFY(editor.editor().viewState().verticalScale < beforeScale.verticalScale &&
                    singerHasVisibility(false) && aligned());
        wheel(240, Qt::AltModifier);
        QTRY_VERIFY(singerHasVisibility(true) && aligned());

        // Shrinking the scroll range at the bottom must not interrupt the return zoom.
        const auto animations = TestSupport::enableAnimationsForScope();
        canvas->setVerticalOffset(canvas->scrollContentSize().height());
        wheel(-120, Qt::AltModifier);
        QTRY_VERIFY(qFuzzyCompare(canvas->scaleY(), beforeScale.verticalScale));
        QVERIFY(aligned());

        auto *sidebar = headers->rootObject();
        sidebar->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(&editor, Qt::Key_Home);
        QTRY_VERIFY(headers->rowRect(0).top() == 0 && aligned());
        QTest::keyClick(&editor, Qt::Key_End);
        const int lastRow = headers->trackCount() - 1;
        QTRY_VERIFY(headers->currentRow() == lastRow && aligned() &&
                    headers->rowRect(lastRow).bottom() <= sidebar->height());

        auto &arrangement = editor.editor();
        const auto viewport = arrangement.viewState();
        const auto canvasWidth = canvas->width();
        QQuickItem slot(editor.contentItem());
        slot.setSize(editor.contentItem()->size());
        arrangement.attachQuickPresentation(&slot);
        QVERIFY(arrangement.focusEditor());
        slot.setVisible(false);
        QVERIFY(!arrangement.panelVisible());
        QVERIFY(!arrangement.focusEditor());
        slot.setVisible(true);
        QCOMPARE(arrangement.viewState(), viewport);
        QVERIFY(arrangement.focusEditor());
        slot.setWidth(slot.width() - 100);
        QCOMPARE(canvas->width(), canvasWidth - 100);
        {
            QQuickItem secondSlot(editor.contentItem());
            secondSlot.setSize(slot.size() + QSizeF(50, 0));
            arrangement.attachQuickPresentation(&secondSlot);
            QCOMPARE(canvas->window(), &editor);
            QCOMPARE(headers->rootObject()->window(), &editor);
            QCOMPARE(canvas->width(), canvasWidth - 50);
        }
        QVERIFY(!arrangement.panelVisible());
        QCOMPARE(canvas->window(), nullptr);
        QCOMPARE(headers->rootObject()->window(), nullptr);
    }
    if (!headerInput) {
        const auto beforeHorizontalScale = editor.editor().viewState();
        wheel(120, Qt::ControlModifier);
        QTRY_VERIFY(editor.editor().viewState().horizontalScale > beforeHorizontalScale.horizontalScale);
        const auto beforeHorizontalScroll = editor.editor().viewState();
        wheel(-120, Qt::ShiftModifier);
        QTRY_VERIFY(editor.editor().viewState().centerTick > beforeHorizontalScroll.centerTick);
        QCOMPARE(editor.editor().viewState().horizontalScale, beforeHorizontalScroll.horizontalScale);
    }
    QCOMPARE(runtime.documentVersion(), document);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), model);
    QVERIFY(!historyManager->canUndo());
}

void ApplicationGuiTests::trackHeaderLaneMenuTogglesBothLanes() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    auto *header = editor.editor().trackListHeader();
    QVERIFY(header && header->rootObject());
    auto *menuButton = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnLaneOptions"));
    QVERIFY(menuButton);
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    const auto choose = [&](const QString &name, bool wasChecked,
                            Qt::Key navigation = Qt::Key_unknown) {
        TestSupport::trackMouseClick(menuButton, Qt::LeftButton, Qt::NoModifier,
                                     menuButton->boundingRect().center());
        QQuickItem *entry = nullptr;
        QTRY_VERIFY((entry = TestSupport::popupControl(name)));
        QCOMPARE(entry->property("marked").toBool(), wasChecked);
        const QPointer<QQuickItem> popupEntry(entry);
        auto *popupWindow = entry->window();
        if (navigation != Qt::Key_unknown) {
            QTest::keyClick(popupWindow, navigation);
            QTRY_VERIFY(entry->hasActiveFocus());
            QTest::keyClick(popupWindow, Qt::Key_Space);
        } else {
            TestSupport::clickPopupControl(entry);
        }
        QTRY_VERIFY(!popupEntry || !popupEntry->isVisible());
    };

    auto *tempoLane = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneView"));
    auto *tempoHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("tempoLaneHeaderView"));
    auto *meterLane = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneView"));
    auto *meterHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("timeSignatureLaneHeaderView"));
    auto *timeLane = editor.findChild<InfoLaneItem *>(QStringLiteral("timeAxisLaneView"));
    auto *timeHeader = editor.findChild<InfoLaneItem *>(QStringLiteral("timeLaneHeaderView"));
    QVERIFY(tempoLane && tempoHeader && meterLane && meterHeader && timeLane && timeHeader);
    QVERIFY(tempoLane->isVisible() && tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    QVERIFY(!timeLane->isVisible() && !timeHeader->isVisible());

    choose(QStringLiteral("menu_actionTempoLane"), true);
    QVERIFY(!tempoLane->isVisible() && !tempoHeader->isVisible());
    QVERIFY(meterLane->isVisible() && meterHeader->isVisible());
    choose(QStringLiteral("menu_actionTimeSignatureLane"), true);
    QVERIFY(!meterLane->isVisible() && !meterHeader->isVisible());

    // The track editor's menu owns only its own window: toggling it here must
    // not touch the piano roll's appearance option.
    const auto pianoRollTimeLane = appOptions->appearance()->showTimeLane;
    choose(QStringLiteral("menu_actionTimeLane"), false);
    QVERIFY(timeLane->isVisible() && timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);
    choose(QStringLiteral("menu_actionTimeLane"), true, Qt::Key_Down);
    QVERIFY(!timeLane->isVisible() && !timeHeader->isVisible());
    QCOMPARE(appOptions->appearance()->showTimeLane, pianoRollTimeLane);
}

void ApplicationGuiTests::trackHeaderInputsCommitAndUndo() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Original lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *headers = editor.editor().trackList();
    QVERIFY(headers);
    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QTRY_VERIFY(editor.isActive() && TestSupport::sidebarRow(headers, 0));
    auto *mute = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnMute"));
    auto *solo = TestSupport::sidebarControl(headers, 0, QStringLiteral("btnSolo"));
    auto *name = TestSupport::sidebarControl(headers, 0, QStringLiteral("leTrackName"));
    QVERIFY(mute && solo && name && name->isVisible());
    historyManager->reset();
    const auto before = runtime.documentVersion();

    const auto originalModel = TestSupport::projectSnapshot(*context->m_appModel);
    auto *sidebar = headers->rootObject();
    auto *canvas = editor.editor().canvas();
    auto *header = editor.editor().trackListHeader();
    auto *timeline = editor.findChild<TimelineItem *>(QStringLiteral("tracksTimelineView"));
    QVERIFY(header && header->rootObject() && timeline);
    const auto initialWidth = sidebar->width();
    const auto dragBy = [&](int distance) {
        const auto start = sidebar->mapToScene({sidebar->width(), sidebar->height() / 2}).toPoint();
        const auto stop = start + QPoint(distance, 0);
        QTest::mousePress(&editor, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&editor, stop);
        QTest::mouseRelease(&editor, Qt::LeftButton, Qt::NoModifier, stop);
    };
    dragBy(-editor.width());
    QTRY_VERIFY(sidebar->width() < initialWidth && sidebar->width() > 0);
    const auto narrow = sidebar->width();
    dragBy(-editor.width());
    QCOMPARE(sidebar->width(), narrow);
    QVERIFY(name->isVisible() && canvas->isVisible());
    dragBy(editor.width());
    QTRY_VERIFY(sidebar->width() > initialWidth && canvas->width() > 0);
    QCOMPARE(header->rootObject()->width(), sidebar->width());
    QCOMPARE(timeline->width(), canvas->width());
    const auto wide = sidebar->width();
    dragBy(editor.width());
    QCOMPARE(sidebar->width(), wide);
    dragBy(qRound(initialWidth - wide));
    QTRY_COMPARE(sidebar->width(), initialWidth);
    QCOMPARE(runtime.documentVersion(), before);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), originalModel);
    QVERIFY(!historyManager->canUndo());

    TestSupport::clickSidebarItem(headers, mute);
    QVERIFY(track->control().mute());
    QVERIFY(!track->control().solo());
    TestSupport::clickSidebarItem(headers, solo);
    QVERIFY(track->control().mute() && track->control().solo());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    TestSupport::clickSidebarItem(headers, name, true);
    QTRY_VERIFY(headers->rootObject()->window()->activeFocusItem() &&
                headers->rootObject()->window()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers->rootObject()->window(), QKeySequence::SelectAll);
    TestSupport::typeTrackText(*headers->rootObject(), QStringLiteral("Discarded name"));
    QTest::keyClick(headers->rootObject()->window(), Qt::Key_Escape);
    QCOMPARE(track->name(), draft.name);
    QCOMPARE(name->property("text").toString(), draft.name);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 2);

    TestSupport::clickSidebarItem(headers, name, true);
    QTRY_VERIFY(headers->rootObject()->window()->activeFocusItem() &&
                headers->rootObject()->window()->activeFocusItem()->objectName() ==
                    QStringLiteral("inlineEditTextField"));
    QTest::keySequence(headers->rootObject()->window(), QKeySequence::SelectAll);
    TestSupport::typeTrackText(*headers->rootObject(), QStringLiteral("Edited lead"));
    QTest::keyClick(headers->rootObject()->window(), Qt::Key_Return);
    QCOMPARE(track->name(), QStringLiteral("Edited lead"));
    QCOMPARE(name->property("text").toString(), track->name());
    QCOMPARE(runtime.documentVersion().revision, before.revision + 3);
    QVERIFY(track->control().mute() && track->control().solo());

    historyManager->undo();
    QCOMPARE(track->name(), draft.name);
    QCOMPARE(name->property("text").toString(), draft.name);
    historyManager->undo();
    QVERIFY(track->control().mute());
    QVERIFY(!track->control().solo());
    QVERIFY(mute->property("active").toBool() && !solo->property("active").toBool());
    historyManager->undo();
    QVERIFY(!track->control().mute() && !track->control().solo());
    QVERIFY(!mute->property("active").toBool() && !solo->property("active").toBool());
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QVERIFY(track->control().mute() && mute->property("active").toBool());

    auto *newTrack = header->rootObject()->findChild<QQuickItem *>(QStringLiteral("btnNewTrack"));
    QVERIFY(newTrack && newTrack->isVisible() && headers);
    const auto beforeAppend = runtime.documentVersion();
    const auto modelBeforeAppend = TestSupport::projectSnapshot(*context->m_appModel);
    QTest::mouseClick(header->rootObject()->window(), Qt::LeftButton, Qt::NoModifier,
                      newTrack->mapToScene(newTrack->boundingRect().center()).toPoint());
    QCOMPARE(context->m_appModel->tracks().size(), 2);
    QCOMPARE(context->m_appModel->tracks().first(), track);
    const auto *appended = context->m_appModel->tracks().last();
    const auto appendedId = appended->id();
    QCOMPARE(appended->name(), TrackController::tr("New Track"));
    QCOMPARE(runtime.documentVersion().revision, beforeAppend.revision + 1);
    QCOMPARE(runtime.documentVersion().documentId, beforeAppend.documentId);
    QTRY_COMPARE(headers->trackCount(), 2);
    auto *appendedControls = headers->trackAt(1);
    QVERIFY(appendedControls);
    QCOMPARE(appendedControls->name(), appended->name());
    QCOMPARE(headers->trackModel()->indexOf(appendedControls), 1);
    QVERIFY(runtime.history().undo(commandContext()));
    QTRY_COMPARE(headers->trackCount(), 1);
    QCOMPARE(TestSupport::projectSnapshot(*context->m_appModel), modelBeforeAppend);
    QVERIFY(runtime.history().redo(commandContext()));
    QTRY_COMPARE(headers->trackCount(), 2);
    QCOMPARE(context->m_appModel->tracks().last()->id(), appendedId);
}

void ApplicationGuiTests::trackColorMenuPreviewsAndCommits() {
    const auto previousCursor = QCursor::pos();
    const auto restoreCursor = qScopeGuard([&] { QCursor::setPos(previousCursor); });
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Color preview");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    auto *track = context->m_appModel->tracks().first();
    auto *controls = editor.editor().trackList();
    QVERIFY(controls);
    editor.resize(1100, 500);
    editor.show();
    editor.requestActivate();
    QVERIFY(QTest::qWaitForWindowFocused(&editor));
    QTRY_VERIFY(TestSupport::sidebarRow(controls, 0));
    historyManager->reset();
    const auto before = runtime.documentVersion();
    const auto originalColor = track->colorIndex();
    const int chosenColor = originalColor == 1 ? 2 : 1;
    const QPoint menuPoint(48, 16);
    const auto swatchName = QStringLiteral("trackColor%1").arg(chosenColor);
    const auto colorTitle = TrackControlView::tr("Track color");
    for (const bool commit : {false, true}) {
        if (commit) {
            TestSupport::trackMouseClick(controls->rootObject(), Qt::RightButton, Qt::NoModifier,
                                         menuPoint);
        } else {
            controls->rootObject()->forceActiveFocus(Qt::TabFocusReason);
            QTRY_VERIFY(controls->rootObject()->hasActiveFocus());
            QTest::keyClick(&editor, Qt::Key_Home);
            QCOMPARE(controls->currentRow(), 0);
            QTest::keyClick(&editor, Qt::Key_Menu);
        }
        QQuickItem *colorAction = nullptr;
        QTRY_VERIFY2((colorAction = TestSupport::popupControl({}, colorTitle)),
                     commit ? "Right-click track menu" : "Keyboard track menu");
        TestSupport::clickPopupControl(colorAction);
        QQuickItem *swatch = nullptr;
        QTRY_VERIFY((swatch = TestSupport::popupControl(swatchName)));
        TestSupport::hoverPopupControl(swatch);
        QTRY_COMPARE(track->colorIndex(), chosenColor);
        QCOMPARE(runtime.documentVersion(), before);
        QVERIFY(!historyManager->canUndo());
        if (commit) {
            TestSupport::clickPopupControl(swatch);
        } else {
            QTest::keyClick(swatch->window(), Qt::Key_Escape);
            QTRY_VERIFY(!TestSupport::popupControl(swatchName));
            QTest::keyClick(colorAction->window(), Qt::Key_Escape);
            QTRY_VERIFY(!TestSupport::popupControl({}, colorTitle));
            QCOMPARE(track->colorIndex(), originalColor);
            QCOMPARE(runtime.documentVersion(), before);
        }
    }
    QCOMPARE(track->colorIndex(), chosenColor);
    QCOMPARE(runtime.documentVersion().revision, before.revision + 1);
    historyManager->undo();
    QCOMPARE(track->colorIndex(), originalColor);
    QVERIFY(!historyManager->canUndo());
    historyManager->redo();
    QCOMPARE(track->colorIndex(), chosenColor);
}

void ApplicationGuiTests::trackAppendSlotRemainsTheLastRow() {
    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().commitNewDocument(
        commandContext(), Automation::DocumentAutomationFacade::newDocumentDraft(false)));
    const auto clearDialogParent = qScopeGuard([] { trackController->setPresentationWindow(nullptr); });
    TestSupport::TrackEditorWindow editor;
    editor.resize(1100, 500);
    editor.show();
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Lead");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));

    auto *list = editor.editor().trackList();
    QVERIFY(list);
    QTRY_VERIFY(list->rootObject() && !list->rootObject()->size().isEmpty());
    const auto assertAppendRowLast = [list] {
        const auto slot = list->rowRect(list->trackCount());
        QVERIFY(slot.isValid());
        QVERIFY(!list->trackAt(list->trackCount()));
        QCOMPARE(list->rowAt(slot.center()), list->trackCount());
        TestSupport::trackMouseClick(list->rootObject(), Qt::LeftButton, Qt::NoModifier, slot.center().toPoint());
        QVERIFY(list->currentRow() < list->trackCount());
    };
    QCOMPARE(list->trackCount(), 1);
    assertAppendRowLast();

    // Inserting above the end keeps the placeholder in place.
    draft.name = QStringLiteral("Harmony");
    QVERIFY(runtime.project().insertTrack(commandContext(), 0, draft));
    QCOMPARE(list->trackCount(), 2);
    assertAppendRowLast();

    QVERIFY(runtime.history().undo(commandContext()));
    QCOMPARE(list->trackCount(), 1);
    assertAppendRowLast();
}
