#include "PianoRollGraphicsView.h"

#include "ClipRangeOverlay.h"
#include "GhostNoteOverlay.h"
#include "GhostNoteSource.h"
#include "NoteAdjacencyUtils.h"
#include "NoteHandleGeometry.h"
#include "NoteHandleOverlay.h"
#include "NoteEditUtils.h"
#include "NoteLyricToolTipController.h"
#include "NoteView.h"
#include "PianoRollBackground.h"
#include "PianoRollGraphicsScene.h"
#include "PianoRollGraphicsViewHelper.h"
#include "PianoRollCoord.h"
#include "PianoRollContextMenuController.h"
#include "PitchDisplayStrategy.h"
#include "NoteInteractionController.h"
#include "PianoRollSelectionModel.h"
#include "PianoRollGraphicsView_p.h"
#include "UI/Views/ClipEditor/AnchorEditor/AnchorOverlayView.h"
#include "UI/Views/Common/EditorPenController.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "UI/Views/Common/EditorResizeUtils.h"
#include "PitchEditorView.h"
#include "PronunciationView.h"
#include "PianoRollEditHandler.h"

#include "DrawNoteHandler.h"
#include "EditPitchAnchorHandler.h"
#include "EraseNoteHandler.h"

#include "SelectNoteHandler.h"
#include "SplitNoteHandler.h"
#include "Controller/ClipController.h"
#include "Controller/PlaybackController.h"
#include "Global/AppGlobal.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/DrawCurve.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/GUI/Controls/InlineTextEditOverlay.h>
#include <lite/Support/Linq.h>
#include <lite/Support/MathUtils.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <climits>
#include <cmath>
#include <limits>

#include <QDebug>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QHideEvent>
#include <QPainterPath>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QScrollBar>
#include <QShowEvent>

namespace Helper = PianoRollGraphicsViewHelper;

namespace {
    void logMissingNoteView(const char *context, const int noteId) {
        qWarning() << "Ignore note update because note view is missing"
                   << "context:" << context << "noteId:" << noteId;
    }
}

PianoRollGraphicsView::PianoRollGraphicsView(PianoRollGraphicsScene *scene, QWidget *parent)
    : TimeGraphicsView(scene, true, parent), d_ptr(new PianoRollGraphicsViewPrivate(this)) {
    Q_D(PianoRollGraphicsView);
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("PianoRollGraphicsView");
    setScaleXMax(5);
    setPixelsPerQuarterNote(pixelsPerQuarterNote);
    setSceneVisibility(false);
    setDragBehavior(DragBehavior::RectSelect);
    setMinimumHeight(0);

    d->m_inlineEditor = new InlineTextEditOverlay(viewport());
    connect(d->m_inlineEditor, &InlineTextEditOverlay::textSubmitted, d,
            &PianoRollGraphicsViewPrivate::onInlineTextSubmitted);
    connect(d->m_inlineEditor, &InlineTextEditOverlay::navigationRequested, d,
            &PianoRollGraphicsViewPrivate::onInlineNavigationRequested);
    connect(d->m_inlineEditor, &InlineTextEditOverlay::editCancelled, d,
            &PianoRollGraphicsViewPrivate::onInlineEditCancelled);
    d->m_lyricToolTip = std::make_unique<NoteLyricToolTipController>(viewport());
    d->m_errorToolTip = std::make_unique<NoteErrorToolTipController>(viewport());

    d->m_selectionModel = new PianoRollSelectionModel(this, d->noteViews, d->noteViewIndex, this);
    d->m_interactionController = new NoteInteractionController(d->m_selectionModel, this, this);

    d->m_gridItem = new PianoRollBackground;
    d->m_gridItem->setPixelsPerQuarterNote(pixelsPerQuarterNote);
    d->m_gridItem->setQuantize(appStatus->pianoRollQuantize);
    setGridItem(d->m_gridItem);
    connect(appStatus, &AppStatus::pianoRollQuantizeChanged, d->m_gridItem,
            &PianoRollBackground::setQuantize);

    d->m_pitchEditor = new PitchEditorView;
    d->m_pitchEditor->setZValue(2);
    connect(d->m_pitchEditor, &CommonParamEditorView::editCompleted, this,
            [](const QList<DrawCurve *> &curves) { Helper::editPitch(curves); });
    connect(d->m_pitchEditor, &CommonParamEditorView::editStarted, this, [d] {
        if (!d->m_clip || d->m_pitchEditSessionActive)
            return;
        d->m_pitchEditSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Param, d->m_clip->id(), {}, {}, {}, {ParamInfo::Pitch});
        d->m_pitchEditSessionActive = true;
        appStatus->currentEditObject = AppStatus::EditObjectType::Param;
    });
    connect(d->m_pitchEditor, &CommonParamEditorView::editCommitted, this,
            [d] { d->endPitchEditSession(EditSessionEndReason::Commit); });
    connect(d->m_pitchEditor, &CommonParamEditorView::editDiscarded, this,
            [d] { d->endPitchEditSession(EditSessionEndReason::Discard); });
    scene->addCommonItem(d->m_pitchEditor);
    d->m_pitchEditor->setTransparentMouseEvents(true);

    d->m_anchorEditor = new AnchorOverlayView(
        [d](const double value) { return d->m_pitchEditor->valueToSceneY(value); },
        [d](const double y) { return d->m_pitchEditor->sceneYToValue(y); });
    d->m_anchorEditor->setZValue(2.5);
    scene->addCommonItem(d->m_anchorEditor);
    d->m_anchorEditor->setTransparentMouseEvents(true);

    d->m_clipRangeOverlay = new ClipRangeOverlay;
    d->m_clipRangeOverlay->setZValue(3);
    scene->addCommonItem(d->m_clipRangeOverlay);

    d->m_ghostSource = new GhostNoteSource(d);
    d->m_ghostOverlay = new GhostNoteOverlay;
    // Above the time grid (-1) and below the notes (0)
    d->m_ghostOverlay->setZValue(-0.5);
    d->m_ghostOverlay->setSource(d->m_ghostSource);
    d->m_ghostOverlay->setVisible(false);
    scene->addCommonItem(d->m_ghostOverlay);
    d->m_ghostOverlay->setTransparentMouseEvents(true);
    connect(d->m_ghostSource, &GhostNoteSource::changed, d->m_ghostOverlay, [d] {
        d->m_ghostOverlay->setVisible(d->m_ghostSource->enabled());
        d->m_ghostOverlay->update();
    });

    // Touch resize handle frame: drawn last, on top of notes and masks
    d->m_noteHandleOverlay = new NoteHandleOverlay;
    d->m_noteHandleOverlay->setZValue(3.5);
    scene->addCommonItem(d->m_noteHandleOverlay);

    auto *splitHandler = new SplitNoteHandler;
    splitHandler->setContext(this, d);
    d->m_handlers.insert(SplitNote, splitHandler);

    auto *eraseHandler = new EraseNoteHandler;
    eraseHandler->setContext(this, d);
    d->m_handlers.insert(EraseNote, eraseHandler);

    auto *drawHandler = new DrawNoteHandler;
    drawHandler->setContext(this, d);
    d->m_handlers.insert(DrawNote, drawHandler);

    auto *selectHandler = new SelectNoteHandler;
    selectHandler->setContext(this, d);
    d->m_handlers.insert(Select, selectHandler);

    auto *intervalSelectHandler = new SelectNoteHandler;
    intervalSelectHandler->setContext(this, d);
    d->m_handlers.insert(IntervalSelect, intervalSelectHandler);

    auto *editPitchAnchorHandler = new EditPitchAnchorHandler;
    editPitchAnchorHandler->setContext(this, d);
    d->m_handlers.insert(EditPitchAnchor, editPitchAnchorHandler);
    d->m_anchorEditor->setOverlayState(&editPitchAnchorHandler->overlayState());
    d->m_pitchEditor->setAnchorOverlayState(&editPitchAnchorHandler->overlayState());
    editPitchAnchorHandler->setAlwaysVisible(true);

    connect(scene, &QGraphicsScene::selectionChanged, this,
            &PianoRollGraphicsView::onSceneSelectionChanged);

    connect(this, &TimeGraphicsView::scaleChanged, this,
            &PianoRollGraphicsView::notifyKeyRangeChanged);
    connect(this, &TimeGraphicsView::visibleRectChanged, this,
            &PianoRollGraphicsView::notifyKeyRangeChanged);
    connect(this, &TimeGraphicsView::scaleChanged, d,
            &PianoRollGraphicsViewPrivate::finishInlineEditing);
    connect(this, &TimeGraphicsView::visibleRectChanged, d,
            &PianoRollGraphicsViewPrivate::finishInlineEditing);
    connect(this, &TimeGraphicsView::sizeChanged, d,
            &PianoRollGraphicsViewPrivate::finishInlineEditing);
    connect(this, &TimeGraphicsView::scaleChanged, d,
            &PianoRollGraphicsViewPrivate::hideHoverToolTips);
    connect(this, &TimeGraphicsView::visibleRectChanged, d,
            &PianoRollGraphicsViewPrivate::hideHoverToolTips);
    connect(this, &TimeGraphicsView::sizeChanged, d,
            &PianoRollGraphicsViewPrivate::hideHoverToolTips);
    // The frame holds the framed note's scene rect, and note views relayout on
    // every scale change. A touch pinch keeps the affordance up and delivers no
    // mouse events, so without this the ring stays at the pre-zoom geometry.
    // Registered after the base ctor's scene-scale relay, so the notes already
    // carry the new scale when this runs.
    connect(this, &TimeGraphicsView::scaleChanged, d,
            &PianoRollGraphicsViewPrivate::syncNoteHandleFrame);
    connect(appStatus, &AppStatus::noteSelectionChanged, d,
            &PianoRollGraphicsViewPrivate::onNoteSelectionChanged);
    connect(appModel, &AppModel::timelineChanged, this, [d] {
        if (d->m_editMode != ModulatePitch || !d->m_clip)
            return;
        d->m_pitchTransformContext.invalidate();
        d->setPitchEditMode(true, false, false, true);
    });

    // Ctrl pressed or released mid-gesture has to reach the preview even when
    // the canvas does not hold the keyboard focus.
    m_modifierWatcher =
        new EditorModifierWatcher(this, [this](const Qt::KeyboardModifiers modifiers) {
            Q_D(PianoRollGraphicsView);
            const auto behavior = d->m_interactionController->mouseMoveBehavior();
            if (!d->m_interactionController->isMouseDown() ||
                (behavior != NoteInteractionController::Move &&
                 behavior != NoteInteractionController::ResizeLeft &&
                 behavior != NoteInteractionController::ResizeRight))
                return;
            updateNoteDragAt(m_lastDragViewportPos, modifiers);
        });
    m_modifierWatcher->setEnabled(true);
}

PianoRollGraphicsView::~PianoRollGraphicsView() {
    Q_D(PianoRollGraphicsView);
    delete d->m_pitchEditor;
    qDeleteAll(d->m_handlers);
    delete d_ptr;
}

void PianoRollGraphicsView::setDataContext(SingingClip *clip) {
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    setSceneLengthExtension(0);
    // 切换 clip 时清空编辑预览，避免残留到新 clip
    appStatus->pianoRollNoteEditPreview = {};
    appStatus->pianoRollNoteErasePreview = {};
    if (clip == nullptr)
        d->moveToNullClipState();
    else
        d->moveToSingingClipState(clip);
}

void PianoRollGraphicsViewPrivate::endPitchEditSession(const EditSessionEndReason reason) {
    if (!m_pitchEditSessionActive)
        return;

    const auto sessionId = m_pitchEditSessionId;
    m_pitchEditSessionActive = false;
    m_pitchEditSessionId = 0;

    if (sessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == sessionId) {
        editSessionManager->endTransaction(sessionId, reason);
    }
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void PianoRollGraphicsView::onSceneSelectionChanged() const {
    Q_D(const PianoRollGraphicsView);
    if (!d->m_selectionModel->selectionChangeBarrier()) {
        const auto notes = selectedNotesId();
        clipController->selectNotes(notes, true);
    }
}

void PianoRollGraphicsView::notifyKeyRangeChanged() {
    emit keyRangeChanged(topKeyIndex(), bottomKeyIndex());
}

bool PianoRollGraphicsView::event(QEvent *event) {
    Q_D(PianoRollGraphicsView);
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        const auto key = dynamic_cast<QKeyEvent *>(event)->key();
        if (d->m_editMode == EditPitchAnchor &&
            AnchorEditor::AnchorEditController::handlesKey(key)) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();
                return true;
            }
        } else if (key == Qt::Key_Escape) {
            discardAction();
        }
    } else if (event->type() == QEvent::WindowDeactivate) {
        d->hideHoverToolTips();
        cancelPointerInteraction();
    } else if (event->type() == QEvent::HoverEnter)
        d->onHoverEnter(dynamic_cast<QHoverEvent *>(event));
    else if (event->type() == QEvent::HoverLeave)
        d->onHoverLeave(dynamic_cast<QHoverEvent *>(event));
    else if (event->type() == QEvent::HoverMove)
        d->onHoverMove(dynamic_cast<QHoverEvent *>(event));
    return TimeGraphicsView::event(event);
}

EditorTouchTarget::ContentHit
    PianoRollGraphicsView::touchContentAt(const QPointF &viewportPosition) const {
    auto *d = const_cast<PianoRollGraphicsViewPrivate *>(d_func());
    const auto position = viewportPosition.toPoint();
    const auto *noteView = d->noteViewForSelectionAt(position);
    if (!noteView)
        return ContentHit::None;
    // Mirrors the RHI backend: an explicit tool owns the note it lands on,
    // plain Select makes a finger select the note before it may drag it.
    if (d->m_editMode != Select)
        return ContentHit::Selected;
    return noteView->isSelected() ? ContentHit::Selected : ContentHit::Unselected;
}

EditorTouchTarget::BlankDragAction PianoRollGraphicsView::touchBlankDragAction() const {
    Q_D(const PianoRollGraphicsView);
    // Mirrors the RHI backend: an explicit tool always wins, plain Select
    // scrolls the blank canvas, and creating a note needs the draw tool.
    if (!d->m_clip || d->m_editMode == Select)
        return BlankDragAction::Pan;
    return BlankDragAction::SyntheticMouse;
}

bool PianoRollGraphicsView::touchFingerEdits() const {
    Q_D(const PianoRollGraphicsView);
    // Mirrors the RHI backend. Only the pitch tools hand the finger over to
    // navigation when the setting is off: Select already scrolls the blank
    // canvas and selects with a tap, and the note tools exist to be dragged.
    // Read per gesture, so the setting takes effect on the next one.
    if (!d->m_clip || !EditorViewGlobal::isPitchEditMode(d->m_editMode))
        return true;
    return appOptions->general()->drawParamWithFinger;
}

void PianoRollGraphicsView::cancelTouchPointerInteraction() {
    cancelPointerInteraction();
}

void PianoRollGraphicsView::cancelPointerInteraction() {
    Q_D(PianoRollGraphicsView);
    discardAction();
    // An interrupted stream has no release to clear the pressed button.
    d->m_interactionController->setMouseDown(false);
    TimeGraphicsView::cancelTouchPointerInteraction();
}

bool PianoRollGraphicsView::touchRelayTextBegin(const QPointF &viewportPosition) {
    Q_D(PianoRollGraphicsView);
    if (!d->m_inlineEditor || !d->m_inlineEditor->isEditing())
        return false;
    if (!d->m_inlineEditor->geometry().contains(viewportPosition.toPoint()))
        return false;
    return d->m_inlineEditor->relayTouchBegin(viewport()->mapToGlobal(viewportPosition.toPoint()));
}

void PianoRollGraphicsView::touchRelayTextMove(const QPointF &viewportPosition) {
    Q_D(PianoRollGraphicsView);
    if (d->m_inlineEditor)
        d->m_inlineEditor->relayTouchMove(viewport()->mapToGlobal(viewportPosition.toPoint()));
}

void PianoRollGraphicsView::touchRelayTextEnd(const QPointF &viewportPosition) {
    Q_D(PianoRollGraphicsView);
    if (d->m_inlineEditor)
        d->m_inlineEditor->relayTouchEnd(viewport()->mapToGlobal(viewportPosition.toPoint()));
}

void PianoRollGraphicsView::touchRelayTextCancel() {
    Q_D(PianoRollGraphicsView);
    if (d->m_inlineEditor)
        d->m_inlineEditor->relayTouchCancel();
}

void PianoRollGraphicsView::contextMenuEvent(QContextMenuEvent *event) {
    Q_D(PianoRollGraphicsView);
    if (!d->m_clip)
        return;

    PianoRollMenuContext context;
    context.globalPos = event->globalPos();
    if (!EditorViewGlobal::isPitchEditMode(d->m_editMode)) {
        const auto scenePos = mapToScene(event->pos());
        context.globalTick = qRound(sceneXToTick(scenePos.x())) + d->m_offset;
        context.keyIndex = 127 - qFloor(scenePos.y() / noteHeight);
        // The pronunciation glyph sits below the note rect, outside notes():
        // hit-test it first and drive the menu entirely from its own id.
        if (auto *pronView = d->pronViewAt(event->pos()); pronView && pronView->id() >= 0) {
            const auto noteId = pronView->id();
            auto *noteView = d->findNoteViewById(noteId);
            if (noteView && !noteView->isSelected())
                d->m_selectionModel->selectOnly(noteView);
            context.target = PianoRollMenuContext::Target::Note;
            context.noteId = noteId;
            context.selectedNoteIds = selectedNotesId();
            if (const auto *note = d->m_clip->findNoteById(noteId)) {
                context.noteLanguage = note->language();
                context.phonemeEditorEnabled =
                    context.selectedNoteIds.size() == 1 && note->canEditPhonemes();
            }
            context.pronunciationTarget = true;
            emit contextMenuRequested(context);
            event->accept();
            return;
        }
        if (auto *noteView = d->noteViewAt(event->pos())) {
            if (!noteView->isSelected())
                d->m_selectionModel->selectOnly(noteView);
            const auto *note = d->m_clip->findNoteById(noteView->id());
            Q_ASSERT(note);
            context.target = PianoRollMenuContext::Target::Note;
            context.noteId = noteView->id();
            context.selectedNoteIds = selectedNotesId();
            context.noteLanguage = note->language();
            context.phonemeEditorEnabled =
                context.selectedNoteIds.size() == 1 && note->canEditPhonemes();
        } else {
            context.target = PianoRollMenuContext::Target::Background;
        }
        emit contextMenuRequested(context);
        event->accept();
    } else if (d->m_editMode == EditPitchAnchor) {
        auto *handler = dynamic_cast<EditPitchAnchorHandler *>(d->m_currentHandler);
        if (handler && handler->prepareMenuContext(event, context))
            emit contextMenuRequested(context);
        event->accept();
    } else {
        TimeGraphicsView::contextMenuEvent(event);
    }
}

void PianoRollGraphicsView::showPianoRollPastePreview(const PianoRollPastePreviewData &data,
                                                      const int globalTick) {
    Q_D(PianoRollGraphicsView);
    if (!d->m_clip || !d->m_selectionModel->pastePreviewViews().isEmpty())
        return;

    const auto localStart = globalTick - d->m_offset;
    for (const auto &note : data.notes) {
        auto *noteView = new NoteView(-1);
        noteView->setPronunciationView(new PronunciationView(-1));
        noteView->setRStart(note.relativeStart + localStart);
        noteView->setLength(note.length);
        noteView->setKeyIndex(note.key);
        noteView->setLyric(note.lyric);
        noteView->setPronunciation(note.pronunciation, note.pronunciationEdited);
        noteView->setOverlapped(note.overlapped);
        noteView->setOpacity(0.35);
        noteView->setAcceptedMouseButtons(Qt::NoButton);
        noteView->setAcceptHoverEvents(false);
        noteView->setFlag(QGraphicsItem::ItemIsSelectable, false);
        if (noteView->pronunciationView())
            noteView->pronunciationView()->setOpacity(0.35);

        scene()->addCommonItem(noteView);
        if (noteView->pronunciationView())
            scene()->addCommonItem(noteView->pronunciationView());
        d->m_selectionModel->appendPastePreviewView(noteView);
    }
}

void PianoRollGraphicsView::clearPianoRollPastePreview() {
    Q_D(PianoRollGraphicsView);
    d->m_selectionModel->clearPastePreviewViews();
}

void PianoRollGraphicsView::showPianoRollSplitPreview(const int noteId, const int globalTick) {
    Q_D(PianoRollGraphicsView);
    auto *handler = dynamic_cast<SplitNoteHandler *>(d->m_handlers.value(SplitNote));
    if (!handler)
        return;
    const auto pos =
        Helper::splitPreviewPosition(d->m_clip, d->m_clip ? d->m_clip->findNoteById(noteId)
                                                          : nullptr,
                                     globalTick);
    if (!pos.valid) {
        handler->hidePreview();
        return;
    }
    handler->showPreview(d->findNoteViewById(noteId), pos.localSplitPos);
}

void PianoRollGraphicsView::clearPianoRollSplitPreview() {
    Q_D(PianoRollGraphicsView);
    if (auto *handler = dynamic_cast<SplitNoteHandler *>(d->m_handlers.value(SplitNote)))
        handler->hidePreview();
}

void PianoRollGraphicsView::setSelectedAnchorInterpolation(const PianoRollAnchorMode mode) {
    Q_D(PianoRollGraphicsView);
    if (auto *handler =
            dynamic_cast<EditPitchAnchorHandler *>(d->m_handlers.value(EditPitchAnchor))) {
        handler->setSelectedInterpolation(mode);
    }
}

void PianoRollGraphicsView::deleteSelectedAnchors() {
    Q_D(PianoRollGraphicsView);
    if (auto *handler =
            dynamic_cast<EditPitchAnchorHandler *>(d->m_handlers.value(EditPitchAnchor))) {
        handler->deleteSelectedNodesFromMenu();
    }
}

void PianoRollGraphicsView::mousePressEvent(QMouseEvent *event) {
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    // On a precise-pointer press the touch affordance was just cleared
    // (EditorTouchController sees the event first), so bring the frame back on
    // screen before hit testing sets out from that same state
    d->syncNoteHandleFrame();
    if (d->m_interactionController->isMouseDown()) {
        qWarning() << "Ignored mousePressEvent" << event
                   << "because there is already one mouse button pressed";
        return;
    }
    // A pen erase stroke is routed by intent rather than by the toolbar: the
    // armed mode does not change, and for the note tools the handler was
    // already swapped for the erase one (beginPenEraseStroke).
    const auto pressMode =
        d->activePenErasure() == EditorPenEraser::EraseNote ? EraseNote : d->m_editMode;
    // The modifier watcher replays the last pointer position when Ctrl arrives
    // before the first move, so it has to start at the press point.
    m_lastDragViewportPos = event->pos();
    // A tap on the error badge asks for the reason instead of interacting. The
    // eraser keeps its own semantics
    if (event->button() == Qt::LeftButton && pressMode != EraseNote) {
        if (auto *badgeView = d->errorBadgeAt(event->pos())) {
            d->showErrorToolTip(*badgeView,
                                d->m_clip->noteInferenceErrors().value(badgeView->id()));
            event->accept();
            return;
        }
    }
    d->m_interactionController->setMouseDown(true, event->button());

    cancelRequested = false;
    d->m_selectionModel->setSelecting(true);
    d->m_selectionModel->setSelectionChangeBarrier(true);
    if (event->button() != Qt::LeftButton && !EditorViewGlobal::isPitchEditMode(d->m_editMode)) {
        d->m_interactionController->setMouseMoveBehavior(NoteInteractionController::None);
        auto *noteView = d->noteViewForSelectionAt(event->pos());
        (void) d->m_selectionModel->applyPressSelection(noteView, false);
        if (!noteView)
            TimeGraphicsView::mousePressEvent(event);
        event->ignore();
        return;
    }

    const auto scenePos = mapToScene(event->position().toPoint());
    const auto tick = static_cast<int>(sceneXToTick(scenePos.x()) + d->m_offset);
    const auto keyIndex = PianoRollCoord::sceneYToKeyIndexInt(scenePos.y(), scaleY() * noteHeight);
    const auto noteView =
        pressMode == Select ? d->noteViewForSelectionAt(event->pos()) : d->noteViewAt(event->pos());
    const auto pronView = d->pronViewAt(event->pos());

    if (pressMode == Select) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
        if (!noteView) {
            d->m_selectionModel->clearSelectionAnchor();
            TimeGraphicsView::mousePressEvent(event);
        }
    } else if (pressMode == DrawNote) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
        else
            TimeGraphicsView::mousePressEvent(event);
    } else if (pressMode == EraseNote) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
        else
            TimeGraphicsView::mousePressEvent(event);
    } else if (pressMode == SplitNote) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
        else
            TimeGraphicsView::mousePressEvent(event);
    } else if (pressMode == IntervalSelect) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
        if (!noteView) {
            d->m_selectionModel->clearSelectionAnchor();
            TimeGraphicsView::mousePressEvent(event);
        }
    } else if (pressMode == EditPitchAnchor) {
        if (d->m_currentHandler)
            d->m_currentHandler->mousePressEvent(event);
    } else
        TimeGraphicsView::mousePressEvent(event);

    if (event->button() == Qt::LeftButton) {
        Qt::Orientations axes;
        const auto behavior = d->m_interactionController->mouseMoveBehavior();
        if (behavior != NoteInteractionController::None) {
            axes = behavior == NoteInteractionController::Move ? (Qt::Horizontal | Qt::Vertical)
                                                               : Qt::Orientations(Qt::Horizontal);
        } else if (d->m_currentHandler) {
            axes = d->m_currentHandler->edgeAutoScrollAxes();
            if (!axes && d->m_editMode == EditPitchAnchor)
                axes = Qt::Horizontal | Qt::Vertical;
        }
        if (axes)
            armEdgeAutoScroll(axes, event->pos());
    }
    event->ignore();
}

void PianoRollGraphicsView::mouseMoveEvent(QMouseEvent *event) {
    Q_D(PianoRollGraphicsView);
    d->syncNoteHandleFrame();

    // Check if any note is being edited, if so, don't handle mouse move events to avoid affecting
    // focus
    bool hasEditingNote = false;
    for (const auto view : d->noteViews) {
        if (view->isEditingLyric()) {
            hasEditingNote = true;
            break;
        }
        if (view->pronunciationView() && view->pronunciationView()->isEditingPronunciation()) {
            hasEditingNote = true;
            break;
        }
    }
    if (hasEditingNote && !d->m_interactionController->isMouseDown()) {
        // If a note is being edited and mouse is not down, return directly without handling mouse
        // move events
        return;
    }

    // Update hover key index for piano keyboard when mouse is over the grid
    if (!d->m_interactionController->isMouseDown()) {
        const auto scenePos = mapToScene(event->position().toPoint());
        const auto keyIndex =
            PianoRollCoord::sceneYToKeyIndexInt(scenePos.y(), scaleY() * noteHeight);
        // Check if mouse is within the view bounds
        const auto viewRect = rect();
        if (viewRect.contains(event->pos())) {
            emit keyHovered(keyIndex);
        }
    }

    // A pen offering an eraser this tool cannot honour: the stroke is swallowed
    // before it can reach the interaction layer, so the handler must not be fed
    // hover moves either — its split marker or dashed anchor preview would
    // describe something the stroke can never do.
    if (!d->m_interactionController->isMouseDown() &&
        EditorPenController::eraseHintRefused(d->penEraserAction())) {
        if (d->m_currentHandler)
            d->m_currentHandler->suppressHoverFeedback();
        return;
    }

    if (d->m_currentHandler) {
        if (d->m_currentHandler->mouseMoveEvent(event)) {
            // Arm edge auto scroll for handler-driven drags (draw/erase/anchor)
            if (const auto axes = d->m_currentHandler->edgeAutoScrollAxes())
                armEdgeAutoScroll(axes);
            return;
        }
    }
    if (d->m_interactionController->mouseMoveBehavior() == NoteInteractionController::None) {
        TimeGraphicsView::mouseMoveEvent(event);
        return;
    }
    if (cancelRequested || d->m_interactionController->isMouseDown() == false)
        return;

    // Moving notes may scroll on both axes; resizing is horizontal only
    armEdgeAutoScroll(d->m_interactionController->mouseMoveBehavior() ==
                              NoteInteractionController::Move
                          ? (Qt::Horizontal | Qt::Vertical)
                          : Qt::Orientations(Qt::Horizontal));

    updateNoteDragAt(event->position().toPoint(), event->modifiers());
}

void PianoRollGraphicsView::updateNoteDragAt(const QPoint &viewportPos,
                                             const Qt::KeyboardModifiers modifiers) {
    Q_D(PianoRollGraphicsView);

    const bool quantizeOff =
        !appStatus->pianoRollQuantizeEnabled || modifiers.testFlag(Qt::AltModifier);
    d->m_interactionController->setTempQuantizeOff(quantizeOff);

    const auto scenePos = mapToScene(viewportPos);
    const auto quantizedTickLength = TimelineSnapUtils::quantizeStep(
        appStatus->pianoRollQuantize, d->m_interactionController->tempQuantizeOff());
    const auto globalTick = sceneXToTick(scenePos.x()) + d->m_offset;
    const auto snappedTick = NoteEditUtils::snapLocalDown(
        globalTick, d->m_offset, quantizedTickLength, appModel->timeline());
    const auto snappedTickNearest = NoteEditUtils::snapLocalNearest(
        globalTick, d->m_offset, quantizedTickLength, appModel->timeline());
    const auto keyIndex = PianoRollCoord::sceneYToKeyIndexInt(scenePos.y(), scaleY() * noteHeight);
    const auto deltaX = sceneXToTick(scenePos.x() - d->m_interactionController->mouseDownPos().x());
    // Ctrl turns a move into a copy, the way the office suites do it: the
    // selected notes keep their places and a duplicate follows the pointer.
    // Resizing has no duplicate form, so the flag only follows move gestures.
    // Alt suspends snapping for the gesture, so the two combine: a Ctrl drag
    // parks the copies on unsnapped positions while Alt is held.
    const auto copyDrag =
        d->m_interactionController->mouseMoveBehavior() == NoteInteractionController::Move &&
        modifiers.testFlag(Qt::ControlModifier);
    if (m_copyDrag != copyDrag)
        setCopyDrag(copyDrag);
    m_dragModifiers = modifiers;
    m_lastDragViewportPos = viewportPos;

    if (!d->m_interactionController->movedBeforeMouseUp()) {
        QList<int> noteIds;
        for (const auto *note : d->m_selectionModel->selectedNoteItems())
            noteIds.append(note->id());
        // The joint boundary drag moves the neighbor too, so its inference cache
        // is part of the same edit session
        if (const auto *jointNeighbor = d->m_interactionController->jointNeighborView();
            jointNeighbor && !noteIds.contains(jointNeighbor->id()))
            noteIds.append(jointNeighbor->id());
        editSessionManager->beginTransaction(AppStatus::EditObjectType::Note,
                                             d->m_clip ? d->m_clip->id() : -1, {}, noteIds);
        appStatus->currentEditObject = AppStatus::EditObjectType::Note;
        d->m_interactionController->setMovedBeforeMouseUp(true);
    }

    // TODO: Optimize note moving and resizing
    if (d->m_interactionController->mouseMoveBehavior() == NoteInteractionController::Move) {
        auto startOffset = NoteEditUtils::moveDelta(deltaX, quantizedTickLength);
        int minLocalStart = std::numeric_limits<int>::max();
        for (const auto *note : d->m_selectionModel->selectedNoteItems())
            minLocalStart = std::min(minLocalStart, note->rStart());
        if (minLocalStart != std::numeric_limits<int>::max())
            startOffset = NoteResizeUtils::clampLeftMoveDelta(startOffset, minLocalStart);
        auto keyOffset = keyIndex - d->m_interactionController->mouseDownKeyIndex();
        if (keyOffset > d->m_interactionController->moveMaxDeltaKey())
            keyOffset = d->m_interactionController->moveMaxDeltaKey();
        if (keyOffset < d->m_interactionController->moveMinDeltaKey())
            keyOffset = d->m_interactionController->moveMinDeltaKey();
        d->m_interactionController->setDeltaTick(startOffset);
        d->m_interactionController->setDeltaKey(keyOffset);
        if (m_copyDrag) {
            // The originals stay on their model geometry: only the ghosts follow.
            updateCopyGhosts(startOffset, keyOffset);
        } else {
            d->m_interactionController->moveSelectedNotes(
                d->m_interactionController->deltaTick(), d->m_interactionController->deltaKey());
        }
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeLeft) {
        const auto *jointNeighbor = d->m_interactionController->jointNeighborView();
        const auto deltaStart = jointNeighbor
                                    ? NoteEditUtils::jointBoundaryDelta(
                                          jointNeighbor->length(),
                                          d->m_interactionController->mouseDownLength(),
                                          d->m_interactionController->mouseDownRStart(),
                                          snappedTick, quantizedTickLength)
                                    : NoteEditUtils::leftResizeDelta(
                                          d->m_interactionController->mouseDownRStart(),
                                          d->m_interactionController->mouseDownLength(),
                                          snappedTick, quantizedTickLength);
        d->m_interactionController->setDeltaTick(deltaStart);
        d->m_interactionController->resizeLeftSelectedNote(d->m_interactionController->deltaTick());
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeRight) {
        const auto *jointNeighbor = d->m_interactionController->jointNeighborView();
        const auto deltaLength = jointNeighbor
                                     ? NoteEditUtils::jointBoundaryDelta(
                                           d->m_interactionController->mouseDownLength(),
                                           jointNeighbor->length(),
                                           d->m_interactionController->mouseDownRStart() +
                                               d->m_interactionController->mouseDownLength(),
                                           snappedTickNearest, quantizedTickLength)
                                     : NoteEditUtils::rightResizeDelta(
                                           d->m_interactionController->mouseDownRStart(),
                                           d->m_interactionController->mouseDownLength(),
                                           snappedTickNearest, quantizedTickLength);
        d->m_interactionController->setDeltaTick(deltaLength);
        d->m_interactionController->resizeRightSelectedNote(
            d->m_interactionController->deltaTick());
    }
    publishNoteEditPreview();
    d->syncNoteHandleFrame();
}

void PianoRollGraphicsView::setCopyDrag(const bool copy) {
    Q_D(PianoRollGraphicsView);
    if (m_copyDrag == copy)
        return;
    m_copyDrag = copy;
    if (copy) {
        // The moved notes go back where the model keeps them; the ghosts take
        // over the follow-the-pointer duty.
        d->m_interactionController->resetSelectedNotesOffset();
    } else {
        clearCopyGhosts();
    }
    viewport()->update();
}

void PianoRollGraphicsView::updateCopyGhosts(const int deltaTick, const int deltaKey) {
    Q_D(PianoRollGraphicsView);
    clearCopyGhosts();
    for (const auto *note : d->m_selectionModel->selectedNoteItems()) {
        auto *ghost = new NoteView(-1);
        ghost->setPronunciationView(new PronunciationView(-1));
        ghost->setRStart(note->rStart() + deltaTick);
        ghost->setLength(note->length());
        ghost->setKeyIndex(note->keyIndex() + deltaKey);
        ghost->setLyric(note->lyric());
        ghost->setPronunciation(note->pronunciation(), note->pronunciationEdited());
        ghost->setOpacity(0.35);
        ghost->setAcceptedMouseButtons(Qt::NoButton);
        ghost->setAcceptHoverEvents(false);
        ghost->setFlag(QGraphicsItem::ItemIsSelectable, false);
        if (ghost->pronunciationView())
            ghost->pronunciationView()->setOpacity(0.35);
        scene()->addCommonItem(ghost);
        if (ghost->pronunciationView())
            scene()->addCommonItem(ghost->pronunciationView());
        m_copyGhostViews.append(ghost);
    }
    viewport()->update();
}

void PianoRollGraphicsView::clearCopyGhosts() {
    for (auto *ghost : m_copyGhostViews) {
        if (ghost->scene() == reinterpret_cast<QGraphicsScene *>(scene())) {
            scene()->removeCommonItem(ghost);
            if (ghost->pronunciationView())
                scene()->removeCommonItem(ghost->pronunciationView());
        }
        delete ghost;
    }
    m_copyGhostViews.clear();
}

bool PianoRollGraphicsView::selectDuplicatedNotes(const QList<int> &copies) {
    Q_D(PianoRollGraphicsView);
    if (copies.isEmpty())
        return false;
    // Duplicating a selection replaces it with the copies it produced, so the
    // next gesture grabs the new notes. The selection itself travels through the
    // platform selection, which the view mirrors like any other change.
    d->m_selectionModel->setSelecting(false);
    clipController->selectNotes(copies, true);
    d->syncNoteHandleFrame();
    return true;
}

void PianoRollGraphicsView::onEdgeAutoScrollFrame(const QPoint &clampedViewportPos,
                                                  const Qt::KeyboardModifiers modifiers) {
    Q_D(PianoRollGraphicsView);
    if (cancelRequested)
        return;

    const auto behavior = d->m_interactionController->mouseMoveBehavior();
    const auto noteCanExtendRight = behavior == NoteInteractionController::Move ||
                                    behavior == NoteInteractionController::ResizeRight ||
                                    dynamic_cast<DrawNoteHandler *>(d->m_currentHandler);
    const auto hBar = horizontalScrollBar();
    if (noteCanExtendRight && clampedViewportPos.x() >= viewport()->rect().right() - 1 &&
        hBar->value() >= hBar->maximum()) {
        const auto visibleTickSpan = std::max(1, qRound(endTick() - startTick()));
        setSceneLengthExtension(sceneLengthExtension() + visibleTickSpan);
    }

    if (d->m_interactionController->mouseMoveBehavior() != NoteInteractionController::None &&
        d->m_interactionController->isMouseDown()) {
        updateNoteDragAt(clampedViewportPos, m_dragModifiers);
        return;
    }
    if (d->m_currentHandler && d->m_currentHandler->edgeAutoScrollAxes()) {
        d->m_currentHandler->continueDragAt(clampedViewportPos);
        return;
    }
    // Rubber band selection is handled by the base class
    TimeGraphicsView::onEdgeAutoScrollFrame(clampedViewportPos, modifiers);
}

void PianoRollGraphicsView::publishNoteEditPreview() const {
    Q_D(const PianoRollGraphicsView);
    QVector<AppStatus::NoteEditPreview> preview;
    const auto behavior = d->m_interactionController->mouseMoveBehavior();
    if (behavior == NoteInteractionController::Move) {
        if (m_copyDrag) {
            // The sources stay where they are, so the thumbnails get the
            // duplicates as transient notes under their own negative ids.
            auto ghostId = -2;
            for (const auto note : d->m_selectionModel->selectedNoteItems()) {
                preview.append(
                    {ghostId--, note->rStart() + d->m_interactionController->deltaTick(),
                     note->length(), note->keyIndex() + d->m_interactionController->deltaKey()});
            }
        } else {
            for (const auto note : d->m_selectionModel->selectedNoteItems()) {
                preview.append({note->id(), note->rStart() + note->startOffset(),
                                note->length() + note->lengthOffset(),
                                note->keyIndex() + note->keyOffset()});
            }
        }
    } else if (behavior == NoteInteractionController::ResizeLeft ||
               behavior == NoteInteractionController::ResizeRight) {
        if (const auto note = d->m_interactionController->currentEditingNote()) {
            preview.append({note->id(), note->rStart() + note->startOffset(),
                            note->length() + note->lengthOffset(),
                            note->keyIndex() + note->keyOffset()});
            // Joint drag: the neighbor follows the same boundary on the track side
            if (const auto neighbor = d->m_interactionController->jointNeighborView()) {
                preview.append({neighbor->id(), neighbor->rStart() + neighbor->startOffset(),
                                neighbor->length() + neighbor->lengthOffset(),
                                neighbor->keyIndex() + neighbor->keyOffset()});
            }
        }
    }
    appStatus->pianoRollNoteEditPreview = preview;
}

void PianoRollGraphicsView::mouseReleaseEvent(QMouseEvent *event) {
    Q_D(PianoRollGraphicsView);
    if (event->button() != d->m_interactionController->mouseDownButton()) {
        qWarning() << "Ignored mouseReleaseEvent" << event;
        return;
    }
    d->m_interactionController->setMouseDown(false);
    if (d->m_currentHandler) {
        if (!cancelRequested) {
            if (d->m_currentHandler->mouseReleaseEvent(event)) {
                cancelRequested = false;
                setSceneLengthExtension(0);
                TimeGraphicsView::mouseReleaseEvent(event);
                return;
            }
        }
        cancelRequested = false;
    }
    if (!cancelRequested) {
        d->m_interactionController->finalizeClickSelection();
        commitAction();
    }
    cancelRequested = false;
    TimeGraphicsView::mouseReleaseEvent(event);
}

void PianoRollGraphicsView::mouseDoubleClickEvent(QMouseEvent *event) {
    // Disable double-click event to prevent deselecting notes when double-clicking on scrollbar
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    if (!(d->m_editMode == Select || d->m_editMode == IntervalSelect || d->m_editMode == DrawNote ||
          d->m_editMode == EditPitchAnchor))
        return;
    if (event->button() != Qt::LeftButton)
        return;

    if (d->m_editMode == EditPitchAnchor) {
        if (d->m_currentHandler)
            d->m_currentHandler->mouseDoubleClickEvent(event);
        return;
    }

    // Check if double-clicked on a note or pronunciation view
    bool handled = false;
    for (const auto item : items(event->pos())) {
        if (const auto noteView = dynamic_cast<NoteView *>(item)) {
            d->onStartEditingNoteLyric(noteView);
            handled = true;
            break;
        }
        if (const auto pronView = dynamic_cast<PronunciationView *>(item)) {
            d->onStartEditingPronunciation(pronView);
            handled = true;
            break;
        }
    }

    // If double-clicked on empty space in Select mode, create a note with current quantize length
    if (!handled && d->m_editMode == Select) {
        const auto scenePos = mapToScene(event->position().toPoint());
        const auto tick = static_cast<int>(sceneXToTick(scenePos.x()) + d->m_offset);
        const auto keyIndex =
            PianoRollCoord::sceneYToKeyIndexInt(scenePos.y(), scaleY() * noteHeight);

        const int noteLength = TimelineSnapUtils::quantizeStep(
            appStatus->pianoRollQuantize, !appStatus->pianoRollQuantizeEnabled);

        d->m_interactionController->setMouseDown(true, Qt::LeftButton);
        d->m_interactionController->setMouseDownPos(scenePos);
        d->m_interactionController->setMouseDownNoteParams(0, 0, keyIndex);

        if (auto *drawHandler =
                dynamic_cast<DrawNoteHandler *>(d->m_handlers.value(DrawNote, nullptr))) {
            drawHandler->prepareForDrawingNote(tick, keyIndex, noteLength);
            d->m_currentHandler = drawHandler;
            armEdgeAutoScroll(Qt::Horizontal, event->pos());
        }
    }
}

void PianoRollGraphicsView::keyPressEvent(QKeyEvent *event) {
    Q_D(PianoRollGraphicsView);
    if (d->m_currentHandler && d->m_currentHandler->keyPressEvent(event))
        return;
    TimeGraphicsView::keyPressEvent(event);
}

void PianoRollGraphicsView::showEvent(QShowEvent *event) {
    Q_D(PianoRollGraphicsView);
    TimeGraphicsView::showEvent(event);
    if (!d->m_initialViewportPositionPending)
        return;

    d->positionViewportAtClipContent();
    d->m_initialViewportPositionPending = false;
}

void PianoRollGraphicsView::hideEvent(QHideEvent *event) {
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    TimeGraphicsView::hideEvent(event);
}

int PianoRollGraphicsView::noteFontPixelSize() const {
    return m_noteFontPixelSize;
}

void PianoRollGraphicsView::setNoteFontPixelSize(const int size) {
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    m_noteFontPixelSize = size;
    for (const auto noteView : d->noteViews)
        noteView->fontPixelSize = size;
}

QColor PianoRollGraphicsView::whiteKeyColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_gridItem->whiteKeyColor();
}

void PianoRollGraphicsView::setWhiteKeyColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_gridItem->setWhiteKeyColor(color);
}

QColor PianoRollGraphicsView::blackKeyColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_gridItem->blackKeyColor();
}

void PianoRollGraphicsView::setBlackKeyColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_gridItem->setBlackKeyColor(color);
}

QColor PianoRollGraphicsView::octaveDividerColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_gridItem->octaveDividerColor();
}

void PianoRollGraphicsView::setOctaveDividerColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_gridItem->setOctaveDividerColor(color);
}

QColor PianoRollGraphicsView::noteSelectedBorderColor() const {
    return NoteView::selectedBorderColor();
}

void PianoRollGraphicsView::setNoteSelectedBorderColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    if (NoteView::selectedBorderColor() == color)
        return;
    NoteView::setSelectedBorderColor(color);
    for (const auto noteView : d->noteViews)
        noteView->update();
}

QColor PianoRollGraphicsView::noteHandleFillColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_noteHandleOverlay->fillColor();
}

void PianoRollGraphicsView::setNoteHandleFillColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_noteHandleOverlay->setFillColor(color);
}

QColor PianoRollGraphicsView::noteHandleBorderColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_noteHandleOverlay->borderColor();
}

void PianoRollGraphicsView::setNoteHandleBorderColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_noteHandleOverlay->setBorderColor(color);
}

QColor PianoRollGraphicsView::noteHandleGripColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_noteHandleOverlay->gripColor();
}

void PianoRollGraphicsView::setNoteHandleGripColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_noteHandleOverlay->setGripColor(color);
}

QColor PianoRollGraphicsView::pronunciationTextColor() const {
    return PronunciationView::textColor();
}

void PianoRollGraphicsView::setPronunciationTextColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    if (PronunciationView::textColor() == color)
        return;
    PronunciationView::setTextColor(color);
    for (const auto noteView : d->noteViews)
        if (const auto pronView = noteView->pronunciationView())
            pronView->update();
}

QColor PianoRollGraphicsView::anchorColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_anchorEditor->anchorColor();
}

void PianoRollGraphicsView::setAnchorColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_anchorEditor->setAnchorColor(color);
}

QColor PianoRollGraphicsView::anchorSelectedColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_anchorEditor->anchorSelectedColor();
}

void PianoRollGraphicsView::setAnchorSelectedColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_anchorEditor->setAnchorSelectedColor(color);
}

QColor PianoRollGraphicsView::anchorCurveColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_anchorEditor->anchorCurveColor();
}

void PianoRollGraphicsView::setAnchorCurveColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_anchorEditor->setAnchorCurveColor(color);
}

QColor PianoRollGraphicsView::anchorPreviewColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_anchorEditor->anchorPreviewColor();
}

void PianoRollGraphicsView::setAnchorPreviewColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_anchorEditor->setAnchorPreviewColor(color);
}

QColor PianoRollGraphicsView::clipRangeOverlayColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_clipRangeOverlay->fillColor();
}

void PianoRollGraphicsView::setClipRangeOverlayColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_clipRangeOverlay->setFillColor(color);
}

QColor PianoRollGraphicsView::splitLineColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_splitLineColor;
}

void PianoRollGraphicsView::setSplitLineColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    if (d->m_splitLineColor == color)
        return;
    d->m_splitLineColor = color;
    if (const auto handler = dynamic_cast<SplitNoteHandler *>(d->m_handlers.value(SplitNote)))
        handler->applySplitLineColor(color);
}

QColor PianoRollGraphicsView::paramGraduateColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_pitchEditor->graduateColor();
}

void PianoRollGraphicsView::setParamGraduateColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_pitchEditor->setGraduateColor(color);
}

QColor PianoRollGraphicsView::paramOriginalCurveColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_pitchEditor->originalCurveColor();
}

void PianoRollGraphicsView::setParamOriginalCurveColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_pitchEditor->setOriginalCurveColor(color);
}

QColor PianoRollGraphicsView::paramEditedCurveColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_pitchEditor->editedCurveColor();
}

void PianoRollGraphicsView::setParamEditedCurveColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_pitchEditor->setEditedCurveColor(color);
}

QColor PianoRollGraphicsView::paramBackgroundLayerColor() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_pitchEditor->backgroundLayerColor();
}

void PianoRollGraphicsView::setParamBackgroundLayerColor(const QColor &color) {
    Q_D(PianoRollGraphicsView);
    d->m_pitchEditor->setBackgroundLayerColor(color);
}

void PianoRollGraphicsView::reset() {
    Q_D(PianoRollGraphicsView);
    d->m_selectionModel->clearSelectionAnchor();
    for (const auto &noteView : d->noteViews) {
        d->removeNoteViewFromScene(noteView);
        delete noteView;
    }
}

QList<int> PianoRollGraphicsView::selectedNotesId() const {
    Q_D(const PianoRollGraphicsView);
    return d->m_selectionModel->selectedNoteIds();
}

void PianoRollGraphicsView::clearNoteSelections(const NoteView *except) {
    Q_D(PianoRollGraphicsView);
    for (const auto noteView : d->noteViews) {
        if (noteView != except && noteView->isSelected())
            noteView->setSelected(false);
    }
}

NoteView *PianoRollGraphicsView::findNoteViewById(const int id) const {
    Q_D(const PianoRollGraphicsView);
    return d->findNoteViewById(id);
}

HistoryFocusVisibility PianoRollGraphicsView::focusVisibility(const HistoryFocus &focus) const {
    Q_D(const PianoRollGraphicsView);
    if (focus.kind != HistoryFocusKind::PianoRollNotes || !focus.isValid() || !d->m_clip ||
        d->m_clip->id() != focus.containerId) {
        return HistoryFocusVisibility::Unavailable;
    }

    QRectF itemBounds;
    for (const auto id : focus.objectIds) {
        if (const auto item = d->findNoteViewById(id)) {
            // Painted borders can extend past the scene edge; navigation follows the note body.
            const auto noteRect = item->mapRectToScene(item->rect());
            itemBounds = itemBounds.isNull() ? noteRect : itemBounds.united(noteRect);
        }
    }
    if (!itemBounds.isNull())
        return logicalVisibleRect().contains(itemBounds) ? HistoryFocusVisibility::Visible
                                                         : HistoryFocusVisibility::ScrollRequired;

    const auto globalStart =
        focus.ticksAreLocal ? d->m_clip->start() + focus.tickStart : focus.tickStart;
    const auto globalEnd = focus.ticksAreLocal ? d->m_clip->start() + focus.tickEnd : focus.tickEnd;
    const auto logicalRect = logicalVisibleRect();
    const auto visibleStartTick = sceneXToTick(logicalRect.left()) + d->m_offset;
    const auto visibleEndTick = sceneXToTick(logicalRect.right()) + d->m_offset;
    const auto tickVisible = globalStart >= visibleStartTick && globalEnd <= visibleEndTick;
    const auto logicalTopKey =
        PianoRollCoord::sceneYToKeyIndexDouble(logicalRect.top(), scaleY() * noteHeight);
    const auto logicalBottomKey =
        PianoRollCoord::sceneYToKeyIndexDouble(logicalRect.bottom(), scaleY() * noteHeight);
    const auto keyVisible = focus.valueStart >= logicalBottomKey && focus.valueEnd <= logicalTopKey;
    return tickVisible && keyVisible ? HistoryFocusVisibility::Visible
                                     : HistoryFocusVisibility::ScrollRequired;
}

bool PianoRollGraphicsView::revealFocus(const HistoryFocus &focus) {
    return revealFocus(focus, true);
}

bool PianoRollGraphicsView::revealFocus(const HistoryFocus &focus, const bool animated) {
    Q_D(PianoRollGraphicsView);
    if (focus.kind != HistoryFocusKind::PianoRollNotes || !focus.isValid() || !d->m_clip ||
        d->m_clip->id() != focus.containerId) {
        return false;
    }

    const auto focusBounds = [this, d, &focus] {
        QRectF bounds;
        for (const auto id : focus.objectIds) {
            if (const auto item = d->findNoteViewById(id)) {
                const auto noteRect = item->mapRectToScene(item->rect());
                bounds = bounds.isNull() ? noteRect : bounds.united(noteRect);
            }
        }
        if (!bounds.isNull())
            return bounds;
        const auto localStart =
            focus.ticksAreLocal ? focus.tickStart : focus.tickStart - d->m_clip->start();
        const auto localEnd =
            focus.ticksAreLocal ? focus.tickEnd : focus.tickEnd - d->m_clip->start();
        const auto left = tickToSceneX(localStart);
        const auto right = tickToSceneX(localEnd);
        const auto keyHeight = scaleY() * noteHeight;
        const auto top = PianoRollCoord::keyIndexToSceneY(focus.valueEnd, keyHeight);
        const auto bottom =
            PianoRollCoord::keyIndexToSceneY(focus.valueStart, keyHeight) + keyHeight;
        return QRectF(left, top, qMax(1.0, right - left), qMax(keyHeight, bottom - top));
    };

    auto bounds = focusBounds();
    if (!bounds.isValid() || bounds.isNull())
        return false;
    constexpr int margin = 24;
    const auto availableWidth = qMax(1, viewport()->width() - margin * 2);
    const auto availableHeight = qMax(1, viewport()->height() - margin * 2);
    auto targetScaleX = scaleX();
    auto targetScaleY = scaleY();
    if (bounds.width() > availableWidth)
        targetScaleX *= availableWidth / bounds.width();
    if (bounds.height() > availableHeight)
        targetScaleY *= availableHeight / bounds.height();
    if (!setViewportScale(targetScaleX, targetScaleY))
        return false;
    bounds = focusBounds();
    ensureSceneRectVisible(bounds, margin, margin, animated);
    return logicalVisibleRect().contains(bounds);
}

void PianoRollGraphicsView::discardAction() {
    Q_D(PianoRollGraphicsView);
    d->m_selectionModel->cancelPressSelection();
    appStatus->pianoRollNoteEditPreview = {};
    appStatus->pianoRollNoteErasePreview = {};
    d->m_pitchEditor->discardAction();
    cancelRequested = true;
    disarmEdgeAutoScroll();
    setSceneLengthExtension(0);
    clearCopyGhosts();
    m_copyDrag = false;
    if (d->m_currentHandler) {
        d->m_currentHandler->discard();
    }
    if (d->m_interactionController->mouseMoveBehavior() == NoteInteractionController::Move) {
        if (d->m_interactionController->movedBeforeMouseUp()) {
            d->m_interactionController->resetSelectedNotesOffset();
        }
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeLeft) {
        d->m_interactionController->resetSelectedNotesOffset();
        if (auto *jointNeighbor = d->m_interactionController->jointNeighborView())
            jointNeighbor->resetOffset();
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeRight) {
        d->m_interactionController->resetSelectedNotesOffset();
        if (auto *jointNeighbor = d->m_interactionController->jointNeighborView())
            jointNeighbor->resetOffset();
    }
    d->m_interactionController->setMouseMoveBehavior(NoteInteractionController::None);
    d->m_interactionController->setDeltaTick(0);
    d->m_interactionController->setDeltaKey(0);
    d->m_interactionController->setMovedBeforeMouseUp(false);
    d->m_interactionController->clearJointResize();
    d->m_interactionController->setCurrentEditingNote(nullptr);

    d->m_selectionModel->setSelecting(false);
    const auto notes = selectedNotesId();
    clipController->selectNotes(notes, true);

    editSessionManager->endActiveTransaction(EditSessionEndReason::Discard);
    appStatus->currentEditObject = AppStatus::EditObjectType::None;
    d->syncNoteHandleFrame();
}

void PianoRollGraphicsView::commitAction() {
    Q_D(PianoRollGraphicsView);
    d->m_pitchEditor->commitAction();
    auto assignedCopies = false;
    if (d->m_interactionController->mouseMoveBehavior() == NoteInteractionController::Move) {
        if (d->m_interactionController->movedBeforeMouseUp()) {
            if (m_copyDrag) {
                // One command for the whole gesture: the copies land together
                // and one undo takes them back. A gesture that stayed on the
                // same tick and key changed nothing, so it creates no copy.
                QList<int> noteIds;
                for (const auto note : d->m_selectionModel->selectedNoteItems())
                    noteIds.append(note->id());
                const auto deltaTick = d->m_interactionController->deltaTick();
                const auto deltaKey = d->m_interactionController->deltaKey();
                if (deltaTick != 0 || deltaKey != 0)
                    assignedCopies = selectDuplicatedNotes(
                        clipController->onDuplicateNotes(noteIds, deltaTick, deltaKey));
            } else {
                d->m_interactionController->resetSelectedNotesOffset();
                d->m_interactionController->handleNotesMoved(
                    d->m_interactionController->deltaTick(),
                    d->m_interactionController->deltaKey());
            }
        }
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeLeft) {
        if (d->m_interactionController->movedBeforeMouseUp() &&
            d->m_interactionController->currentEditingNote()) {
            auto *jointNeighbor = d->m_interactionController->jointNeighborView();
            d->m_interactionController->resetSelectedNotesOffset();
            if (jointNeighbor)
                jointNeighbor->resetOffset();
            const auto minimumLength = TimelineSnapUtils::quantizeStep(
                appStatus->pianoRollQuantize, d->m_interactionController->tempQuantizeOff());
            if (jointNeighbor) {
                NoteInteractionController::handleNoteSharedBoundaryResized(
                    jointNeighbor->id(), d->m_interactionController->currentEditingNote()->id(),
                    d->m_interactionController->deltaTick(), minimumLength);
            } else {
                NoteInteractionController::handleNoteLeftResized(
                    d->m_interactionController->currentEditingNote()->id(),
                    d->m_interactionController->deltaTick(), minimumLength);
            }
        }
    } else if (d->m_interactionController->mouseMoveBehavior() ==
               NoteInteractionController::ResizeRight) {
        if (d->m_interactionController->movedBeforeMouseUp() &&
            d->m_interactionController->currentEditingNote()) {
            auto *jointNeighbor = d->m_interactionController->jointNeighborView();
            d->m_interactionController->resetSelectedNotesOffset();
            if (jointNeighbor)
                jointNeighbor->resetOffset();
            const auto minimumLength = TimelineSnapUtils::quantizeStep(
                appStatus->pianoRollQuantize, d->m_interactionController->tempQuantizeOff());
            if (jointNeighbor) {
                NoteInteractionController::handleNoteSharedBoundaryResized(
                    d->m_interactionController->currentEditingNote()->id(), jointNeighbor->id(),
                    d->m_interactionController->deltaTick(), minimumLength);
            } else {
                NoteInteractionController::handleNoteRightResized(
                    d->m_interactionController->currentEditingNote()->id(),
                    d->m_interactionController->deltaTick(), minimumLength);
            }
        }
    }
    // model 写入完成后才清空预览，避免轨道先画旧几何再跳变
    appStatus->pianoRollNoteEditPreview = {};
    appStatus->pianoRollNoteErasePreview = {};
    setSceneLengthExtension(0);
    // The copies now live in the model, so the translucent previews have to go
    // with the rest of the gesture state.
    clearCopyGhosts();
    m_copyDrag = false;
    d->m_interactionController->setMouseMoveBehavior(NoteInteractionController::None);
    d->m_interactionController->setDeltaTick(0);
    d->m_interactionController->setDeltaKey(0);
    d->m_interactionController->setMovedBeforeMouseUp(false);
    d->m_interactionController->clearJointResize();
    d->m_interactionController->setCurrentEditingNote(nullptr);

    d->m_selectionModel->setSelecting(false);
    if (!assignedCopies) {
        const auto notes = selectedNotesId();
        clipController->selectNotes(notes, true);
    }

    editSessionManager->endActiveTransaction(EditSessionEndReason::Commit);
    appStatus->currentEditObject = AppStatus::EditObjectType::None;
    d->syncNoteHandleFrame();
}

double PianoRollGraphicsView::topKeyIndex() const {
    return PianoRollCoord::sceneYToKeyIndexDouble(visibleRect().top(), scaleY() * noteHeight);
}

double PianoRollGraphicsView::bottomKeyIndex() const {
    return PianoRollCoord::sceneYToKeyIndexDouble(visibleRect().bottom(), scaleY() * noteHeight);
}

double PianoRollGraphicsView::centerKeyIndex() const {
    return PianoRollCoord::centerYToKeyIndex(visibleRect().center().y(), scaleY() * noteHeight);
}

void PianoRollGraphicsView::setViewportCenterAt(const double tick, const double keyIndex,
                                                const bool animated) {
    setViewportCenterAtTick(tick);
    setViewportCenterAtKeyIndex(keyIndex, animated);
}

void PianoRollGraphicsView::setViewportCenterAtKeyIndex(const double keyIndex,
                                                        const bool animated) {
    const auto centerY = PianoRollCoord::keyIndexToCenterY(keyIndex, scaleY() * noteHeight);
    const auto vBarValue = qRound(centerY - viewport()->height() * 0.5);
    if (animated)
        verticalBarAnimateTo(vBarValue);
    else
        setVerticalBarValue(vBarValue);
}

void PianoRollGraphicsView::setEditMode(const PianoRollEditMode mode) {
    Q_D(PianoRollGraphicsView);
    d->hideHoverToolTips();
    if (d->m_editMode != mode) {
        d->finishInlineEditing();
        discardAction();
    }

    if (d->m_currentHandler)
        d->m_currentHandler->deactivate();

    d->m_editMode = mode;
    d->m_currentHandler = d->m_handlers.value(mode, nullptr);

    const auto displayMode = PitchDisplayStrategy::displayModeForEditMode(mode);
    d->m_pitchEditor->setDisplayMode(displayMode);
    d->m_anchorEditor->setDisplayMode(displayMode);

    if (d->m_currentHandler) {
        d->m_currentHandler->activate();
    }

    if (mode == Select)
        setDragBehavior(DragBehavior::RectSelect);
    else if (mode == IntervalSelect)
        setDragBehavior(DragBehavior::IntervalSelect);
    else
        setDragBehavior(DragBehavior::None);

    d->applyToolPitchEditMode();
    if (mode == EditPitchAnchor)
        d->m_pitchEditor->setTransparentMouseEvents(true);

    d->syncNoteHandleFrame();
}

void PianoRollGraphicsViewPrivate::applyToolPitchEditMode() {
    // One place decides what the pitch editor is armed with for a tool, so the
    // pen layer can borrow the erase variant for a stroke and hand the tool's
    // own variant back afterwards without re-deriving anything.
    switch (m_editMode) {
        case ErasePitch:
            setPitchEditMode(true, true);
            break;
        case TracePitch:
            setPitchEditMode(true, false, true);
            break;
        case ModulatePitch:
            setPitchEditMode(true, false, false, true);
            break;
        case DrawPitch:
        case EditPitchAnchor:
            setPitchEditMode(true, false);
            break;
        default:
            setPitchEditMode(false, false);
            break;
    }
}

EditorPenEraser PianoRollGraphicsViewPrivate::penEraserAction() const {
    if (!m_clip)
        return EditorPenEraser::Unsupported;
    return EditorPenPolicy::pianoRoll(m_editMode);
}

EditorPenEraser PianoRollGraphicsViewPrivate::activePenErasure() const {
    // The intent is process wide, so the tool has to answer for itself: only
    // the tools that can erase see anything at all from an erase stroke.
    if (!EditorPointer::isPenEraseIntentActive())
        return EditorPenEraser::Unsupported;
    return penEraserAction();
}

void PianoRollGraphicsViewPrivate::beginPenEraseStroke(const EditorPenEraser action) {
    switch (action) {
        case EditorPenEraser::EraseNote:
            // Swap the handler, not the tool: the toolbar highlight stays where
            // the user put it, and "this tool does not respond" needs no extra
            // branch anywhere, because the pen layer never gets here for it.
            m_currentHandler = m_handlers.value(EraseNote, nullptr);
            break;
        case EditorPenEraser::EraseParam:
            // Whatever pitch tool is armed, this stroke erases the curve.
            setPitchEditMode(true, true);
            break;
        case EditorPenEraser::Unsupported:
            break;
    }
}

void PianoRollGraphicsViewPrivate::endPenEraseStroke() {
    restoreHandler();
    applyToolPitchEditMode();
}

EditorPenEraser PianoRollGraphicsView::penEraserAction() const {
    Q_D(const PianoRollGraphicsView);
    return d->penEraserAction();
}

void PianoRollGraphicsView::beginPenEraserStroke() {
    Q_D(PianoRollGraphicsView);
    d->beginPenEraseStroke(d->penEraserAction());
}

void PianoRollGraphicsView::endPenEraserStroke() {
    Q_D(PianoRollGraphicsView);
    d->endPenEraseStroke();
}

void PianoRollGraphicsView::abortPenEraseStroke() {
    Q_D(PianoRollGraphicsView);
    cancelPointerInteraction();
    d->endPenEraseStroke();
}

void PianoRollGraphicsViewPrivate::restoreHandler() {
    m_currentHandler = m_handlers.value(m_editMode, nullptr);
}

bool PianoRollGraphicsViewPrivate::isInlineEditing() const {
    return m_inlineEditor && m_inlineEditor->isEditing();
}

void PianoRollGraphicsViewPrivate::onNoteChanged(const SingingClip::NoteChangeType type,
                                                 const QList<Note *> &notes) {
    hideHoverToolTips();
    // Inline lyrics hold an edit lock: non-destructive property updates fired
    // while the inference pipeline applies results (Original/Edited word or
    // pronunciation changes) must not close an active edit. Only removal of
    // the edited note breaks the lock, discarding the pending text instead of
    // submitting it to a removed note.
    if (isInlineEditing() && type == SingingClip::Remove) {
        for (const auto *note : notes) {
            if (note->id() == m_inlineEditingNoteId) {
                m_inlineEditor->dismiss(true);
                break;
            }
        }
    }
    if (type == SingingClip::Insert)
        for (const auto &note : notes)
            handleNoteInserted(note);
    else if (type == SingingClip::Remove) {
        for (const auto &note : notes)
            handleNoteRemoved(note);
        QList<int> notesId;
        for (const auto &note : notes)
            notesId.append(note->id());
        clipController->unselectNotes(notesId);
    } else if (type == SingingClip::TimeKeyPropertyChange) {
        for (const auto &note : notes)
            updateNoteTimeAndKey(note);
    } else if (type == SingingClip::OriginalWordPropertyChange ||
               type == SingingClip::EditedWordPropertyChange ||
               type == SingingClip::EditedPronunciationOnly) {
        for (const auto &note : notes)
            updateNoteWord(note);
    }

    m_selectionModel->updateOverlappedState();
    m_pitchTransformContext.invalidate();
    if (m_editMode == ModulatePitch)
        setPitchEditMode(true, false, false, true);
    // Inserts, removals and time-key changes all invalidate the frame's geometry
    // (a removal also makes the target id disappear)
    syncNoteHandleFrame();
}

void PianoRollGraphicsViewPrivate::onNoteSelectionChanged() {
    Q_Q(PianoRollGraphicsView);
    // Selection sync must not break the inline lock: the overlay itself
    // submits on any outside click, so an active edit stays open while typing
    // and background selection updates cannot close the editor.
    if (!isInlineEditing())
        finishInlineEditing();
    if (m_clip)
        m_selectionModel->updateSceneSelectionState();
    syncNoteHandleFrame();
}

void PianoRollGraphicsViewPrivate::onParamChanged(const ParamInfo::Name name,
                                                  const Param::Type type) const {
    if (name == ParamInfo::Pitch) {
        const auto pitchParam = m_clip->params.getParamByName(name);
        updatePitch(type, *pitchParam);
    }
}

void PianoRollGraphicsViewPrivate::onStartEditingNoteLyric(NoteView *noteView) {
    Q_Q(PianoRollGraphicsView);
    if (!noteView || noteView->id() < 0 || !m_clip)
        return;
    if (m_inlineEditField == InlineEditField::Lyric && m_inlineEditingNoteId == noteView->id() &&
        m_inlineEditor->isEditing())
        return;

    hideHoverToolTips();
    finishInlineEditing();

    m_inlineEditField = InlineEditField::Lyric;
    m_inlineEditingNoteId = noteView->id();
    noteView->setEditingLyric(true);

    auto anchorRect = q->mapFromScene(noteView->sceneBoundingRect()).boundingRect();
    const auto viewportRect = q->viewport()->rect();
    const int width = qMin(viewportRect.width(), qMax(40, anchorRect.width()));
    const int height = qMin(viewportRect.height(), qMax(20, anchorRect.height()));
    anchorRect.setSize({width, height});
    anchorRect.moveLeft(qBound(0, anchorRect.left(), viewportRect.width() - width));
    anchorRect.moveTop(qBound(0, anchorRect.top(), viewportRect.height() - height));

    QFont font;
    font.setPixelSize(noteView->fontPixelSize);
    const QVariantMap properties = {
        {QStringLiteral("editRole"),          QStringLiteral("Lyric")},
        {QStringLiteral("navigationEnabled"), true                   },
    };
    m_inlineEditor->showAt(anchorRect, noteView->lyric(), font, properties);
}

void PianoRollGraphicsViewPrivate::finishInlineEditing() {
    if (m_inlineEditor && m_inlineEditor->isEditing())
        m_inlineEditor->submit();
}

void PianoRollGraphicsViewPrivate::onInlineTextSubmitted(const QString &text) {
    const auto field = m_inlineEditField;
    const int noteId = m_inlineEditingNoteId;
    onInlineEditCancelled();
    if (field == InlineEditField::Lyric)
        applyLyricEdit(noteId, text);
    else if (field == InlineEditField::Pronunciation)
        applyPronunciationEdit(noteId, text);
}

void PianoRollGraphicsViewPrivate::applyLyricEdit(const int noteId, const QString &text) {
    if (!m_clip)
        return;
    const auto note = m_clip->findNoteById(noteId);
    if (!note)
        return;

    auto lyric = text.trimmed();
    if (lyric.isEmpty())
        // Empty edits restore the default for the note's effective singing language.
        lyric = appOptions->general()->defaultLyricForLanguage(note->resolvedLanguage());
    if (lyric == note->lyric())
        return;

    clipController->onNoteLyricEdited(noteId, lyric);
}

void PianoRollGraphicsViewPrivate::onInlineNavigationRequested(const QString &text,
                                                               const bool backwards) {
    Q_Q(PianoRollGraphicsView);
    const int noteId = m_inlineEditingNoteId;
    auto *currentNoteView = findNoteViewById(noteId);
    onInlineTextSubmitted(text);
    const auto nextNoteView = findAdjacentNoteView(currentNoteView, backwards);
    if (nextNoteView) {
        m_selectionModel->selectOnly(nextNoteView);
        const auto notes = q->selectedNotesId();
        clipController->selectNotes(notes, true);
        onStartEditingNoteLyric(nextNoteView);
    }
}

void PianoRollGraphicsViewPrivate::onInlineEditCancelled() {
    const auto field = m_inlineEditField;
    const int noteId = m_inlineEditingNoteId;
    m_inlineEditField = InlineEditField::None;
    m_inlineEditingNoteId = -1;
    if (const auto noteView = findNoteViewById(noteId)) {
        if (field == InlineEditField::Lyric)
            noteView->setEditingLyric(false);
        else if (field == InlineEditField::Pronunciation && noteView->pronunciationView())
            noteView->pronunciationView()->setEditingPronunciation(false);
    }
}

NoteView *PianoRollGraphicsViewPrivate::findAdjacentNoteView(NoteView *currentNoteView,
                                                             const bool backwards) const {
    if (!currentNoteView)
        return nullptr;
    const auto orderedViews = m_selectionModel->orderedNoteItems();
    const auto index = orderedViews.indexOf(currentNoteView);
    const auto targetIndex = backwards ? index - 1 : index + 1;
    return targetIndex >= 0 && targetIndex < orderedViews.size() ? orderedViews.at(targetIndex)
                                                                 : nullptr;
}

void PianoRollGraphicsViewPrivate::onStartEditingPronunciation(PronunciationView *pronView) {
    Q_Q(PianoRollGraphicsView);
    if (!pronView || pronView->id() < 0 || !m_clip)
        return;
    if (m_inlineEditField == InlineEditField::Pronunciation &&
        m_inlineEditingNoteId == pronView->id() && m_inlineEditor->isEditing())
        return;

    hideHoverToolTips();
    finishInlineEditing();
    const auto note = m_clip->findNoteById(pronView->id());
    if (!note)
        return;

    m_inlineEditField = InlineEditField::Pronunciation;
    m_inlineEditingNoteId = pronView->id();
    pronView->setEditingPronunciation(true);

    auto anchorRect = q->mapFromScene(pronView->sceneBoundingRect()).boundingRect();
    const auto viewportRect = q->viewport()->rect();
    const int width = qMin(viewportRect.width(), qMax(40, anchorRect.width()));
    const int height = qMin(viewportRect.height(), qMax(20, anchorRect.height()));
    anchorRect.setSize({width, height});
    anchorRect.moveLeft(qBound(0, anchorRect.left(), viewportRect.width() - width));
    anchorRect.moveTop(qBound(0, anchorRect.top(), viewportRect.height() - height));

    QFont font;
    if (const auto noteView = findNoteViewById(pronView->id()))
        font.setPixelSize(noteView->fontPixelSize);
    const auto pronunciation = note->pronunciation();
    const auto displayText =
        pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
    const QVariantMap properties = {
        {QStringLiteral("editRole"), QStringLiteral("Pronunciation")},
    };
    m_inlineEditor->showAt(anchorRect, displayText, font, properties);
}

void PianoRollGraphicsViewPrivate::applyPronunciationEdit(const int noteId, const QString &text) {
    if (!m_clip)
        return;
    const auto note = m_clip->findNoteById(noteId);
    if (!note)
        return;
    const auto pronunciation = note->pronunciation();
    const auto displayText =
        pronunciation.isEdited() ? pronunciation.edited : pronunciation.original;
    const auto editedText = text.trimmed();
    if (editedText == displayText || editedText == pronunciation.edited)
        return;

    clipController->onNotePronunciationEdited(noteId, editedText);
}

void PianoRollGraphicsViewPrivate::moveToNullClipState() {
    Q_Q(PianoRollGraphicsView);
    m_selectionModel->clearSelectionAnchor();
    finishInlineEditing();
    m_pitchEditor->cancelEdit();
    endPitchEditSession(EditSessionEndReason::Cancel);
    q->setSceneVisibility(false);
    q->setEnabled(false);
    m_pitchEditor->clearParams();
    m_pitchTransformContext.clear();
    while (m_notes.count() > 0)
        handleNoteRemoved(m_notes.first());
    if (m_clip) {
        disconnect(m_clip, nullptr, this, nullptr);
    }
    m_clip = nullptr;
    m_selectionModel->setDataContext(nullptr);
    m_interactionController->setDataContext(nullptr);
    m_ghostSource->setHostClip(nullptr);
    m_initialViewportPositionPending = false;
    syncNoteHandleFrame();
}

void PianoRollGraphicsViewPrivate::moveToSingingClipState(SingingClip *clip) {
    Q_Q(PianoRollGraphicsView);
    m_selectionModel->clearSelectionAnchor();
    finishInlineEditing();
    m_pitchEditor->cancelEdit();
    endPitchEditSession(EditSessionEndReason::Cancel);
    m_selectionModel->setSelectionChangeBarrier(true);
    while (m_notes.count() > 0)
        handleNoteRemoved(m_notes.first());
    if (m_clip) {
        disconnect(m_clip, nullptr, this, nullptr);
    }

    m_clip = clip;
    m_selectionModel->setDataContext(clip);
    m_interactionController->setDataContext(clip);
    m_offset = clip->start();
    q->setOffset(m_offset);
    q->setSceneVisibility(true);
    q->setEnabled(true);
    q->setSceneLength(m_clip->length());
    m_clipRangeOverlay->setClipRange(clip->clipStart(), clip->clipLen());
    m_ghostOverlay->setOffset(m_offset);
    m_ghostSource->setHostClip(clip);

    for (const auto note : clip->notes())
        handleNoteInserted(note);
    positionViewportAtClipContent();
    m_initialViewportPositionPending = !q->isVisible();

    updatePitch(Param::Original, *m_clip->params.getParamByName(ParamInfo::Pitch));
    updatePitch(Param::Edited, *m_clip->params.getParamByName(ParamInfo::Pitch));
    m_pitchTransformContext.clear();
    if (m_editMode == ModulatePitch)
        setPitchEditMode(true, false, false, true);

    connect(clip, &SingingClip::propertyChanged, this,
            &PianoRollGraphicsViewPrivate::onClipPropertyChanged);
    connect(clip, &SingingClip::noteChanged, this, &PianoRollGraphicsViewPrivate::onNoteChanged);
    connect(clip, &SingingClip::paramChanged, this, &PianoRollGraphicsViewPrivate::onParamChanged);
    connect(clip, &SingingClip::noteInferenceErrorsChanged, this, [this, q] {
        hideHoverToolTips();
        syncNoteInferenceErrors();
        q->viewport()->update();
    });
    m_selectionModel->setSelectionChangeBarrier(false);
    syncNoteInferenceErrors();
    syncNoteHandleFrame();
}

void PianoRollGraphicsViewPrivate::syncNoteInferenceErrors() {
    static const QHash<int, NoteInferenceErrorInfo> kEmptyErrors;
    const auto &errors = m_clip ? m_clip->noteInferenceErrors() : kEmptyErrors;
    for (auto *view : noteViews)
        view->setInferenceError(errors.contains(view->id()));
}

void PianoRollGraphicsViewPrivate::positionViewportAtClipContent() {
    Q_Q(PianoRollGraphicsView);
    if (!m_clip)
        return;

    if (m_clip->notes().count() > 0) {
        const auto firstNote = *m_clip->notes().begin();
        auto tickRange = q->endTick() - q->startTick();
        auto targetStart = firstNote->globalStart() - tickRange * 0.3;
        q->setViewportStartTick(targetStart);
        q->setViewportCenterAtKeyIndex(firstNote->keyIndex());
    } else
        q->setViewportStartTick(m_clip->start());
}

void PianoRollGraphicsViewPrivate::updateNoteTimeAndKey(const Note *note) const {
    const auto noteView = findNoteViewById(note->id());
    if (!noteView) {
        logMissingNoteView("time-key", note->id());
        return;
    }
    Helper::updateNoteTimeAndKey(*noteView, *note);
}

void PianoRollGraphicsViewPrivate::updateNoteWord(const Note *note) const {
    const auto noteView = findNoteViewById(note->id());
    if (!noteView) {
        logMissingNoteView("word", note->id());
        return;
    }
    Helper::updateNoteWord(*noteView, *note);
}

void PianoRollGraphicsViewPrivate::setPitchEditMode(const bool on, const bool isErase,
                                                    const bool isTrace, const bool isScale) {
    Q_Q(PianoRollGraphicsView);
    if (on)
        q->setCursor(Qt::ArrowCursor);

    m_isEditPitchMode = on;
    for (const auto note : noteViews)
        note->setEditingPitch(on);
    m_pitchEditor->setTransparentMouseEvents(!on);
    m_pitchEditor->setEraseMode(isErase);
    m_pitchEditor->setTraceMode(isTrace);
    if (isScale && m_clip) {
        m_pitchTransformContext.rebuild(m_clip);
        m_pitchEditor->setCurveTransformMode(
            CurveTransform::Kind::ModulatePitch,
            [this](const int localTick) {
                return appModel->tickToMs((m_clip ? m_clip->start() : 0) + localTick);
            },
            m_pitchTransformContext.partitions(),
            [this](const int localTick) {
                return m_pitchTransformContext.baselineAtTick(localTick);
            });
    } else {
        m_pitchEditor->setCurveTransformMode(std::nullopt);
    }
}

NoteView *PianoRollGraphicsViewPrivate::noteViewAt(const QPoint &pos) {
    Q_Q(PianoRollGraphicsView);
    // A finger has no hover cursor; the grab target can only be explained by the
    // drawn ring. The left/right bands hang outside the note's edge where items()
    // cannot find a body — but once a neighbouring note covers the band, the scan
    // always hits the unselected neighbour first and a trailing fallback never
    // gets its turn, degrading the handle into canvas panning. Under the
    // affordance the band therefore comes first in the hit order: it participates
    // in hit testing only while the affordance is active, so mouse and pen hits
    // stay point-for-point identical to before; a neighbour under the band is
    // picked via its own body outside the band instead.
    if (EditorPointer::touchAffordanceActive() && m_handleFramedNoteId >= 0 &&
        !m_noteHandleOverlay->noteSceneRect().isEmpty() &&
        m_noteHandleOverlay->frameContains(q->mapToScene(pos))) {
        return findNoteViewById(m_handleFramedNoteId);
    }
    for (const auto item : q->items(pos))
        if (const auto noteItem = dynamic_cast<NoteView *>(item))
            return noteItem;
    return nullptr;
}

NoteView *PianoRollGraphicsViewPrivate::noteViewForSelectionAt(const QPoint &pos) {
    if (auto *noteView = noteViewAt(pos))
        return noteView;
    const auto *pronunciation = pronViewAt(pos);
    return pronunciation ? findNoteViewById(pronunciation->id()) : nullptr;
}

// The handle frame is drawn only when exactly one note is selected: multi-select
// keeps the existing selection highlight, and the current resize already applies
// to the one note pressed anyway.
NoteView *PianoRollGraphicsViewPrivate::framedNoteView() const {
    if (!m_clip)
        return nullptr;
    const auto selected = m_selectionModel->selectedNoteItems();
    if (selected.size() != 1)
        return nullptr;
    return selected.first();
}

QRectF PianoRollGraphicsViewPrivate::noteHandleSceneRect(const NoteView *view) const {
    if (!view)
        return {};
    // NoteView does no transform scaling; updateRectAndPos() computes its geometry
    // from scaleX/scaleY itself, so item coordinates are scene coordinates and the
    // model rectangle equals pos + rect.
    return {view->pos(), view->rect().size()};
}

void PianoRollGraphicsViewPrivate::syncNoteHandleFrame() {
    // Without the touch affordance the frame can never appear, so this hot
    // mouse-move path stays free of cost
    if (!EditorPointer::touchAffordanceActive() && m_handleFramedNoteId < 0 &&
        m_noteHandleOverlay->noteSceneRect().isEmpty()) {
        return;
    }
    const auto noteView = framedNoteView();
    // The inline lyric editor covers the note, so that note's handle steps aside
    const auto inlineEditing =
        noteView && isInlineEditing() && noteView->id() == m_inlineEditingNoteId;
    const auto visible = NoteHandleGeometry::frameVisible(EditorPointer::touchAffordanceActive(),
                                                         noteView ? 1 : 0, m_editMode,
                                                         inlineEditing);
    m_handleFramedNoteId = visible ? noteView->id() : -1;
    m_interactionController->setHandleFramedNoteId(m_handleFramedNoteId);
    m_noteHandleOverlay->setNoteSceneRect(visible ? noteHandleSceneRect(noteView) : QRectF());
}

PronunciationView *PianoRollGraphicsViewPrivate::pronViewAt(const QPoint &pos) {
    Q_Q(PianoRollGraphicsView);
    for (const auto item : q->items(pos))
        if (const auto pronView = dynamic_cast<PronunciationView *>(item))
            return pronView;
    return nullptr;
}

// When erasing notes, the operation might be cancelled (e.g., pressing ESC),
// but in some cases (e.g., pronunciation updates) we still need to find and modify their properties
NoteView *PianoRollGraphicsViewPrivate::findNoteViewById(const int id) const {
    if (auto *view = noteViewIndex.value(id, nullptr))
        return view;
    return MathUtils::findItemById<NoteView *>(m_selectionModel->noteViewsToErase(), id);
}

void PianoRollGraphicsViewPrivate::handleNoteInserted(Note *note) {
    Q_Q(PianoRollGraphicsView);
    m_selectionModel->setSelectionChangeBarrier(true);
    const auto noteView = Helper::buildNoteView(*note);
    noteView->fontPixelSize = q->m_noteFontPixelSize;
    noteView->setEditingPitch(m_isEditPitchMode);
    addNoteViewToScene(noteView);
    m_notes.append(note);
    m_selectionModel->setSelectionChangeBarrier(false);
}

void PianoRollGraphicsViewPrivate::handleNoteRemoved(Note *note) {
    m_selectionModel->invalidateSelectionAnchor(note->id());
    if (m_inlineEditingNoteId == note->id())
        finishInlineEditing();
    m_selectionModel->setSelectionChangeBarrier(true);
    const auto noteView = findNoteViewById(note->id());
    if (!noteView) {
        logMissingNoteView("remove", note->id());
        m_notes.removeOne(note);
        disconnect(note, nullptr, this, nullptr);
        m_selectionModel->setSelectionChangeBarrier(false);
        return;
    }
    removeNoteViewFromScene(noteView);
    delete noteView;
    m_notes.removeOne(note);
    disconnect(note, nullptr, this, nullptr);
    m_selectionModel->setSelectionChangeBarrier(false);
}

void PianoRollGraphicsViewPrivate::addNoteViewToScene(NoteView *view) {
    Q_Q(PianoRollGraphicsView);
    q->scene()->addCommonItem(view);
    q->scene()->addCommonItem(view->pronunciationView());
    noteViews.append(view);
    noteViewIndex.insert(view->id(), view);
}

void PianoRollGraphicsViewPrivate::removeNoteViewFromScene(NoteView *view) {
    Q_Q(PianoRollGraphicsView);
    if (view->scene() == q->scene()) {
        q->scene()->removeCommonItem(view);
        q->scene()->removeCommonItem(view->pronunciationView());
    }
    noteViews.removeOne(view);
    noteViewIndex.remove(view->id());
}

void PianoRollGraphicsViewPrivate::onHoverEnter(QHoverEvent *event) {
    if (m_currentHandler)
        m_currentHandler->hoverEnterEvent(event);
}

void PianoRollGraphicsViewPrivate::onHoverLeave(QHoverEvent *event) {
    Q_Q(PianoRollGraphicsView);
    if (m_currentHandler)
        m_currentHandler->hoverLeaveEvent(event);
    hideHoverToolTips();
    emit q->keyHoverCleared();
}

void PianoRollGraphicsViewPrivate::onHoverMove(const QHoverEvent *event) {
    Q_Q(PianoRollGraphicsView);
    // Hover only ever comes from a pointer that can hover; seeing one means it is
    // time to yield to the cursor hints
    syncNoteHandleFrame();
    if (m_interactionController->isMouseDown()) {
        hideHoverToolTips();
        return;
    }

    updateHoverToolTips(event->position().toPoint());

    // The pen eraser outranks the tool's own cursor while it is in range and
    // this tool has something it could erase. This is the view's half of the
    // hover hint: EditorPenController re-applies the same cursor when the pen
    // changes state without moving (a barrel press mid-hover), but a hover move
    // arrives here and would otherwise put the tool cursor back.
    const auto penEraser = penEraserAction();
    if (EditorPenController::eraseHintFor(penEraser)) {
        q->setCursor(EditorPenController::eraseCursor());
        return;
    }

    // The other half: the pen is offering an eraser this tool has no use for,
    // so the stroke will be swallowed whole. Nothing this tool draws on hover
    // may stay up — the split marker and the anchor preview both promise an
    // action the stroke can never perform — and the cursor says so.
    if (EditorPenController::eraseHintRefused(penEraser)) {
        if (m_currentHandler)
            m_currentHandler->suppressHoverFeedback();
        q->setCursor(Qt::ForbiddenCursor);
        return;
    }

    if (m_isEditPitchMode)
        return;

    // Update keyboard hover based on mouse position
    const auto scenePos = q->mapToScene(event->position().toPoint());
    const auto keyIndex =
        PianoRollCoord::sceneYToKeyIndexInt(scenePos.y(), q->scaleY() * noteHeight);
    emit q->keyHovered(keyIndex);

    if (m_editMode == SplitNote) {
        if (m_currentHandler) {
            m_currentHandler->hoverMoveEvent(const_cast<QHoverEvent *>(event));
            return;
        }
    }

    if (m_editMode == EraseNote) {
        q->setCursor(Qt::ArrowCursor);
        return;
    }

    const auto noteView = noteViewAt(event->position().toPoint());
    if (!noteView || noteView->id() < 0) {
        q->setCursor(Qt::ArrowCursor);
        return;
    }

    const auto rPos = noteView->mapFromScene(scenePos);
    // The hover cursor resolves edges only inside the note: the handle area is for
    // the finger, and the mouse never sees the frame there anyway
    const auto edge = NoteHandleGeometry::resizeEdgeAt(rPos, noteView->rect(),
                                                       EditorPointer::resizeTolerance(), false);
    if (edge == EditorResizeUtils::HorizontalEdge::None) {
        q->setCursor(Qt::ArrowCursor);
        return;
    }
    // Shift offers the joint boundary drag; a neighbor that does not share the
    // boundary (gap or overlap) cannot follow it, so the cursor refuses instead
    // of letting the drag pull one note away from the other
    if (m_clip && event->modifiers().testFlag(Qt::ShiftModifier)) {
        const auto neighbor = NoteAdjacencyUtils::neighborForEdge(
            m_clip, m_clip->findNoteById(noteView->id()), edge);
        if (neighbor.neighbor && !neighbor.exactlyAdjacent) {
            q->setCursor(Qt::ForbiddenCursor);
            return;
        }
    }
    q->setCursor(Qt::SizeHorCursor);
}

NoteView *PianoRollGraphicsViewPrivate::errorBadgeAt(const QPoint &pos) {
    Q_Q(PianoRollGraphicsView);
    if (!m_clip || m_clip->noteInferenceErrors().isEmpty())
        return nullptr;
    const auto scenePos = q->mapToScene(pos);
    for (auto iterator = noteViews.rbegin(); iterator != noteViews.rend(); ++iterator) {
        auto *view = *iterator;
        if (!view->hasInferenceError())
            continue;
        if (PianoRollGraphicsViewHelper::noteErrorBadgeRect(view->rect())
                .contains(view->mapFromScene(scenePos)))
            return view;
    }
    return nullptr;
}

void PianoRollGraphicsViewPrivate::updateHoverToolTips(const QPoint &position) {
    Q_Q(PianoRollGraphicsView);
    // The error badge outranks the elided-lyric tooltip: a pointer resting on
    // the badge asks why the note is silent
    if (auto *badgeView = errorBadgeAt(position)) {
        m_lyricToolTip->hide();
        showErrorToolTip(*badgeView, m_clip->noteInferenceErrors().value(badgeView->id()), true);
        return;
    }
    if (m_errorToolTip)
        m_errorToolTip->hide();

    auto *noteView = noteViewAt(position);
    if (!noteView || noteView->id() < 0 || (m_inlineEditor && m_inlineEditor->isEditing()) ||
        !m_clip) {
        hideHoverToolTips();
        return;
    }

    if (!noteView->isLyricElided(q->visibleRect())) {
        hideHoverToolTips();
        return;
    }

    const auto noteRect = q->mapFromScene(noteView->sceneBoundingRect())
                              .boundingRect()
                              .intersected(q->viewport()->rect());
    m_lyricToolTip->showFor(noteView->id(), noteView->lyric(),
                            {q->viewport()->mapToGlobal(noteRect.topLeft()), noteRect.size()});
}

void PianoRollGraphicsViewPrivate::showErrorToolTip(const NoteView &noteView,
                                                    const NoteInferenceErrorInfo &error,
                                                    bool delayed) {
    Q_Q(PianoRollGraphicsView);
    // Anchor the card on the badge the pointer rests on, not on the note: the
    // note's visible rect drifts with zoom and viewport clipping, and the card
    // gap would land right on the badge, which hangs above the note's top edge
    const auto badgeRect = q->mapFromScene(noteView.mapRectToScene(
                                               PianoRollGraphicsViewHelper::noteErrorBadgeRect(
                                                   noteView.rect())))
                               .boundingRect()
                               .intersected(q->viewport()->rect());
    // The task detail replaces the generic body when present: repeating the
    // generic explanation next to its specific cause is just noise
    auto message = error.detail.isEmpty()
                       ? PianoRollGraphicsViewHelper::noteInferenceErrorText(error)
                       : error.detail;
    const QRect screenAnchor = {q->viewport()->mapToGlobal(badgeRect.topLeft()),
                                badgeRect.size()};
    if (delayed)
        m_errorToolTip->hoverFor(noteView.id(),
                                 PianoRollGraphicsViewHelper::noteInferenceErrorTitle(error.reason),
                                 message, screenAnchor);
    else
        m_errorToolTip->showFor(noteView.id(),
                                PianoRollGraphicsViewHelper::noteInferenceErrorTitle(error.reason),
                                message, screenAnchor);
}

void PianoRollGraphicsViewPrivate::hideHoverToolTips() {
    if (m_lyricToolTip)
        m_lyricToolTip->hide();
    if (m_errorToolTip)
        m_errorToolTip->hide();
}

void PianoRollGraphicsViewPrivate::onClipPropertyChanged() {
    Q_Q(PianoRollGraphicsView);
    hideHoverToolTips();
    m_offset = m_clip->start();
    q->setOffset(m_offset);
    q->setSceneLength(m_clip->length());
    m_clipRangeOverlay->setClipRange(m_clip->clipStart(), m_clip->clipLen());
    m_ghostOverlay->setOffset(m_offset);

    for (const auto note : m_notes) {
        updateNoteTimeAndKey(note);
    }
    m_pitchTransformContext.invalidate();
    if (m_editMode == ModulatePitch)
        setPitchEditMode(true, false, false, true);
}

void PianoRollGraphicsViewPrivate::updatePitch(const Param::Type paramType,
                                               const Param &param) const {
    Helper::updatePitch(paramType, param, *m_pitchEditor);
    if (paramType == Param::Edited) {
        auto *handler = dynamic_cast<EditPitchAnchorHandler *>(m_handlers.value(EditPitchAnchor));
        if (handler)
            Helper::updateAnchorPitch(param, *handler);
    }
}
