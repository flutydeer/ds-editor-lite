#include "PianoRollNoteEditor.h"
#include "PianoRollScene.h"
#include "PianoRollCanvasItem.h"
#include "NoteAdjacencyUtils.h"
#include "NoteHandleGeometry.h"
#include "NoteEditUtils.h"
#include "NoteLyricPresentation.h"
#include "PianoRollUtils.h"
#include "Controller/ClipController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/Inference/EditSessionManager.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/MusicBase/TimelineSnapUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QMouseEvent>
#include <algorithm>
#include <cmath>
#include <climits>
#include <utility>

using namespace ClipEditorGlobal;
using InlineEditField = PianoRollScene::InlineEditField;

PianoRollNoteEditor::PianoRollNoteEditor(PianoRollScene &scene) : m_scene(scene) {
    ObjectContext::connect(appOptions, &AppOptions::optionsChanged, scene.canvas,
                           [this](AppOptionsGlobal::Option option) {
                               if (option == AppOptionsGlobal::General ||
                                   option == AppOptionsGlobal::All)
                                   updateAudition();
                           });
}

Note *PianoRollNoteEditor::noteAt(const QPointF &viewportPosition) const {
    if (!m_scene.clip)
        return nullptr;
    // A visible touch handle extends outside the note. Hit the band before the
    // neighboring note body so a drag on the handle always resizes its owner.
    if (auto *framed = framedNote();
        framed &&
        NoteHandleGeometry::sideBandContains(m_scene.noteViewportRect(framed), viewportPosition))
        return framed;
    const auto tick = m_scene.localTickAt(viewportPosition);
    const auto key = m_scene.keyAt(viewportPosition);
    for (auto iterator = m_scene.clip->notes().rbegin(); iterator != m_scene.clip->notes().rend();
         ++iterator) {
        auto *note = *iterator;
        if (erasedNoteIds.contains(note->id()))
            continue;
        if (note->keyIndex() == key && tick >= note->localStart() &&
            tick <= note->localStart() + note->length())
            return note;
    }
    return nullptr;
}

bool PianoRollNoteEditor::noteHandleFrameVisible(bool touch) const {
    if (!m_scene.clip)
        return false;
    const auto selected = appStatus->selectedNotes.get();
    const auto inlineEditing = m_scene.inlineEditField != InlineEditField::None &&
                               selected.size() == 1 &&
                               selected.first() == m_scene.inlineEditingNoteId;
    return NoteHandleGeometry::frameVisible(touch, selected.size(), m_scene.editMode,
                                            inlineEditing);
}

Note *PianoRollNoteEditor::framedNote(bool touch) const {
    const auto id = framedNoteId(touch);
    return id >= 0 ? m_scene.clip->findNoteById(id) : nullptr;
}

QList<int> PianoRollNoteEditor::orderedNoteIds() const {
    QList<int> result;
    if (m_scene.clip) {
        result.reserve(m_scene.clip->notes().count());
        for (const auto *note : m_scene.clip->notes())
            result.append(note->id());
    }
    return result;
}

void PianoRollNoteEditor::syncNoteSelection(const QList<int> &selection) {
    noteSelection.synchronize(selection);
    if (appStatus->selectedNotes.get() != selection)
        clipController->selectNotes(selection, true);
}

bool PianoRollNoteEditor::noteEditingEnabled() const {
    return NoteHandleGeometry::toolAllowsHandles(m_scene.editMode);
}

PianoRollNoteEditor::Interaction
    PianoRollNoteEditor::noteInteractionAt(const Note *note,
                                           const QPointF &viewportPosition) const {
    if (!note)
        return Interaction::None;
    const auto rect = m_scene.noteViewportRect(note);
    // For the note wearing the handles, the grab zone also includes the handle
    // width beyond the left/right edges
    const auto framesActive = note->id() == framedNoteId();
    const auto edge = NoteHandleGeometry::resizeEdgeAt(
        viewportPosition, rect, EditorPointer::resizeTolerance(), framesActive);
    if (edge == EditorResizeUtils::HorizontalEdge::Left)
        return Interaction::ResizeLeft;
    if (edge == EditorResizeUtils::HorizontalEdge::Right)
        return Interaction::ResizeRight;
    return Interaction::Move;
}

EditorResizeUtils::HorizontalEdge
    PianoRollNoteEditor::horizontalEdgeOf(const Interaction interaction) {
    return interaction == Interaction::ResizeLeft    ? EditorResizeUtils::HorizontalEdge::Left
           : interaction == Interaction::ResizeRight ? EditorResizeUtils::HorizontalEdge::Right
                                                     : EditorResizeUtils::HorizontalEdge::None;
}

// The frame's target note id, -1 for none. One read-only policy serves both
// drawing and hit testing
int PianoRollNoteEditor::framedNoteId(bool touch) const {
    if (!noteHandleFrameVisible(touch))
        return -1;
    const auto selected = appStatus->selectedNotes.get();
    return selected.size() == 1 ? selected.first() : -1;
}

void PianoRollNoteEditor::eraseNoteAt(const QPointF &viewportPosition) {
    auto *note = noteAt(viewportPosition);
    if (!note || erasedNoteIds.contains(note->id()))
        return;
    if (noteEraseSessionId == 0 && !editSessionManager->hasActiveTransaction()) {
        noteEraseSessionId = editSessionManager->beginTransaction(
            AppStatus::EditObjectType::Note, m_scene.clip ? m_scene.clip->id() : -1, {}, {}, {}, {},
            true);
    }
    appStatus->currentEditObject = AppStatus::EditObjectType::Note;
    erasedNoteIds.append(note->id());
    appStatus->pianoRollNoteErasePreview = erasedNoteIds;
    editSessionManager->addNoteIds({note->id()});
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::finishNoteErase(const EditSessionEndReason reason) {
    if (!noteErasing && erasedNoteIds.isEmpty() && noteEraseSessionId == 0)
        return;
    if (reason == EditSessionEndReason::Commit && !erasedNoteIds.isEmpty())
        clipController->onRemoveNotes(erasedNoteIds);
    appStatus->pianoRollNoteErasePreview = {};
    erasedNoteIds.clear();
    noteErasing = false;
    if (noteEraseSessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == noteEraseSessionId) {
        editSessionManager->endTransaction(noteEraseSessionId, reason);
    }
    noteEraseSessionId = 0;
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::clearSplitPreview() {
    if (splitPreviewNoteId < 0)
        return;
    splitPreviewNoteId = -1;
    splitPreviewTick = 0;
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::updateSplitPreview(const QPointF &viewportPosition) {
    if (!m_scene.clip || m_scene.editMode != SplitNote) {
        clearSplitPreview();
        return;
    }

    auto *note = noteAt(viewportPosition);
    if (!note) {
        clearSplitPreview();
        return;
    }

    const auto quantizedTickLength = TimelineSnapUtils::quantizeStep(
        appStatus->pianoRollQuantize, !appStatus->pianoRollQuantizeEnabled);
    const auto globalTick = m_scene.localTickAt(viewportPosition) + m_scene.clip->start();
    const auto snappedGlobalTick =
        TimelineSnapUtils::snapNearest(globalTick, quantizedTickLength, appModel->timeline());
    const auto snappedLocalTick = snappedGlobalTick - m_scene.clip->start();
    const auto noteEnd = note->localStart() + note->length();
    if (snappedLocalTick <= note->localStart() || snappedLocalTick >= noteEnd) {
        clearSplitPreview();
        return;
    }

    if (splitPreviewNoteId == note->id() && splitPreviewTick == snappedLocalTick)
        return;
    splitPreviewNoteId = note->id();
    splitPreviewTick = snappedLocalTick;
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::showSplitPreview(const int noteId, const int globalTick) {
    if (!m_scene.clip) {
        clearSplitPreview();
        return;
    }
    const auto pos = PianoRollUtils::splitPreviewPosition(
        m_scene.clip, m_scene.clip->findNoteById(noteId), globalTick);
    if (!pos.valid) {
        clearSplitPreview();
        return;
    }
    if (splitPreviewNoteId == noteId && splitPreviewTick == pos.localSplitPos)
        return;
    splitPreviewNoteId = noteId;
    splitPreviewTick = pos.localSplitPos;
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::setPastePreview(const PianoRollPastePreviewData &data,
                                          const int globalTick) {
    pastePreviewNotes.clear();
    if (!m_scene.clip || data.notes.isEmpty()) {
        m_scene.scheduleSnapshot();
        return;
    }

    const auto localPreviewStart = globalTick - m_scene.clip->start();
    pastePreviewNotes.reserve(data.notes.size());
    for (const auto &note : data.notes)
        pastePreviewNotes.append({note.relativeStart + localPreviewStart, note.length, note.key,
                                  note.lyric, note.pronunciation, note.pronunciationEdited,
                                  note.overlapped});
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::clearPastePreview() {
    if (pastePreviewNotes.isEmpty())
        return;
    pastePreviewNotes.clear();
    m_scene.scheduleSnapshot();
}

Note *PianoRollNoteEditor::pronunciationAt(const QPointF &viewportPosition) const {
    if (!m_scene.clip)
        return nullptr;
    for (auto iterator = m_scene.clip->notes().rbegin(); iterator != m_scene.clip->notes().rend();
         ++iterator) {
        auto *note = *iterator;
        if (NoteLyricPresentation::pronunciationBounds(m_scene.noteViewportRect(note))
                .contains(viewportPosition) &&
            !note->pronunciation().result().isEmpty()) {
            return note;
        }
    }
    return nullptr;
}

Note *PianoRollNoteEditor::noteForSelectionAt(const QPointF &viewportPosition) const {
    if (auto *note = noteAt(viewportPosition))
        return note;
    return pronunciationAt(viewportPosition);
}

PianoRollNoteEditor::NoteContextTarget
    PianoRollNoteEditor::noteContextTargetAt(const QPointF &viewportPosition) const {
    if (auto *note = pronunciationAt(viewportPosition))
        return {note, true};
    return {noteAt(viewportPosition), false};
}

void PianoRollNoteEditor::beginNoteEditSession(const QList<int> &noteIds,
                                               const bool wholeClipScope) {
    if (!m_scene.clip || noteEditSessionId != 0)
        return;
    noteEditSessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Note, m_scene.clip->id(), {}, noteIds, {}, {}, wholeClipScope);
    appStatus->currentEditObject = AppStatus::EditObjectType::Note;
}

void PianoRollNoteEditor::finishNoteEditSession(const EditSessionEndReason reason) {
    if (noteEditSessionId != 0 && editSessionManager->hasActiveTransaction() &&
        editSessionManager->activeSession().sessionId == noteEditSessionId) {
        editSessionManager->endTransaction(noteEditSessionId, reason);
    }
    noteEditSessionId = 0;
    if (!editSessionManager->hasActiveTransaction())
        appStatus->currentEditObject = AppStatus::EditObjectType::None;
}

void PianoRollNoteEditor::synchronizeSelection(const QList<int> &selection) {
    noteSelection.synchronize(selection);
    selectedNoteIds = QSet<int>(selection.cbegin(), selection.cend());
}

void PianoRollNoteEditor::cancel() {
    discardNoteInteraction();
    finishNoteErase(EditSessionEndReason::Discard);
}

void PianoRollNoteEditor::resetForClip() {
    noteSelection.clearAnchor();
    cancel();
    clearSplitPreview();
    clearPastePreview();
}

void PianoRollNoteEditor::beginErase(const QPointF &position) {
    noteErasing = true;
    eraseNoteAt(position);
}

void PianoRollNoteEditor::dragTo(const QPointF &position, Qt::KeyboardModifiers modifiers) {
    if (noteErasing)
        eraseNoteAt(position);
    else if (interaction == Interaction::Draw)
        updateDrawNote(position);
    else if (interaction == Interaction::RectSelect)
        updateRubberBandSelection(position);
    else if (interaction != Interaction::None) {
        updateInteractionDelta(position, modifiers);
        m_scene.scheduleSnapshot();
    }
}

Qt::Orientations PianoRollNoteEditor::autoScrollAxes() const {
    if (noteErasing || interaction == Interaction::Move ||
        (interaction == Interaction::RectSelect && m_scene.editMode != IntervalSelect))
        return Qt::Horizontal | Qt::Vertical;
    return active() ? Qt::Horizontal : Qt::Orientations{};
}

bool PianoRollNoteEditor::extendsScene() const {
    return interaction == Interaction::Move || interaction == Interaction::ResizeRight ||
           interaction == Interaction::Draw;
}

std::optional<QRectF> PianoRollNoteEditor::selectionRect() const {
    if (interaction != Interaction::RectSelect)
        return std::nullopt;
    return QRectF(rubberBandStart, rubberBandEnd).normalized();
}

std::optional<PianoRollNoteEditor::SplitPreview> PianoRollNoteEditor::splitPreview() const {
    if (splitPreviewNoteId < 0 || !m_scene.clip)
        return std::nullopt;
    const auto *note = m_scene.clip->findNoteById(splitPreviewNoteId);
    if (!note || splitPreviewTick <= note->localStart() ||
        splitPreviewTick >= note->localStart() + note->length())
        return std::nullopt;
    return SplitPreview{splitPreviewTick, note->keyIndex()};
}

std::optional<EditorPreview::Note> PianoRollNoteEditor::draft() const {
    if (interaction != Interaction::Draw || drawEnd <= drawStart)
        return std::nullopt;
    return EditorPreview::Note{-1, drawStart, drawEnd - drawStart, drawKey};
}

EditorPreview::Note PianoRollNoteEditor::projectedNote(const Note &note) const {
    EditorPreview::Note result{note.id(), note.localStart(), note.length(), note.keyIndex()};
    if (interaction == Interaction::Move && selected(note.id())) {
        result.rStart += interactionDeltaTick;
        result.keyIndex += interactionDeltaKey;
    } else if (interaction == Interaction::ResizeLeft || interaction == Interaction::ResizeRight) {
        const bool neighbor = jointResizeActive && note.id() == jointNeighborId;
        if (!neighbor && note.id() != interactionNoteId)
            return result;
        // The same boundary is the opposite edge of the adjacent note.
        const bool left = (interaction == Interaction::ResizeLeft) != neighbor;
        if (left)
            result.rStart += interactionDeltaTick;
        result.length += left ? -interactionDeltaTick : interactionDeltaTick;
    }
    return result;
}

EditorPreview::Note PianoRollNoteEditor::displayedNote(const Note &note) const {
    if (copyDrag)
        return {note.id(), note.localStart(), note.length(), note.keyIndex()};
    return projectedNote(note);
}

void PianoRollNoteEditor::publishNoteEditPreview() const {
    QVector<AppStatus::NoteEditPreview> preview;
    if (m_scene.clip) {
        if (const auto drawing = draft()) {
            preview.append(*drawing);
        } else if (interaction == Interaction::Move) {
            // Temporary ids keep the original notes in the arrangement during a copy.
            int ghostId = -2;
            for (int id : appStatus->selectedNotes.get()) {
                if (const auto *note = m_scene.clip->findNoteById(id)) {
                    auto projected = projectedNote(*note);
                    if (copyDrag)
                        projected.id = ghostId--;
                    preview.append(projected);
                }
            }
        } else if (interaction == Interaction::ResizeLeft ||
                   interaction == Interaction::ResizeRight) {
            if (const auto *note = m_scene.clip->findNoteById(interactionNoteId))
                preview.append(projectedNote(*note));
            if (jointResizeActive) {
                if (const auto *neighbor = m_scene.clip->findNoteById(jointNeighborId))
                    preview.append(projectedNote(*neighbor));
            }
        }
    }
    appStatus->pianoRollNoteEditPreview = preview;
}

void PianoRollNoteEditor::updateAudition() {
    if (!appOptions->general()->previewNotesWhileEditing || interaction == Interaction::None ||
        interaction == Interaction::RectSelect) {
        audition.stop();
    } else if (interaction == Interaction::Draw) {
        audition.play(drawKey);
    } else if (interaction == Interaction::Move) {
        audition.play(interactionKey + interactionDeltaKey);
    } else {
        audition.play(interactionKey);
    }
}

void PianoRollNoteEditor::resetNoteInteraction() {
    audition.stop();
    m_scene.setSceneLengthExtension(0);
    interaction = Interaction::None;
    interactionNoteId = -1;
    interactionDeltaTick = 0;
    interactionDeltaKey = 0;
    interactionMinimumLength = 1;
    interactionMoved = false;
    copyDrag = false;
    jointResizeActive = false;
    jointNeighborId = -1;
    drawStart = 0;
    drawEnd = 0;
}

void PianoRollNoteEditor::discardNoteInteraction() {
    noteSelection.cancelPress();
    if (interaction == Interaction::None && noteEditSessionId == 0) {
        return;
    }
    appStatus->pianoRollNoteEditPreview = {};
    resetNoteInteraction();
    finishNoteEditSession(EditSessionEndReason::Discard);
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::beginDrawNote(const QPointF &viewportPosition) {
    discardNoteInteraction();
    syncNoteSelection({});
    noteSelection.clearAnchor();
    interaction = Interaction::Draw;
    const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize,
                                                      !appStatus->pianoRollQuantizeEnabled);
    const auto snappedStart =
        NoteEditUtils::snapLocalDown(m_scene.localTickAt(viewportPosition) + m_scene.clip->start(),
                                     m_scene.clip->start(), step, appModel->timeline());
    drawStart = std::max(0, snappedStart);
    drawEnd = drawStart + step;
    drawKey = m_scene.keyAt(viewportPosition);
    updateAudition();
    beginNoteEditSession({}, true);
    publishNoteEditPreview();
    m_scene.scheduleSnapshot();
}

EditorSelectionUtils::PressResult
    PianoRollNoteEditor::updateNoteSelection(const Note *note,
                                             const Qt::KeyboardModifiers modifiers) {
    const auto noteId = note ? note->id() : -1;
    const auto result =
        noteSelection.press(appStatus->selectedNotes.get(), orderedNoteIds(), noteId, modifiers);
    syncNoteSelection(result.selection);
    return result;
}

void PianoRollNoteEditor::updateContextNoteSelection(const Note *note) {
    noteSelection.cancelPress();
    const auto noteId = note ? note->id() : -1;
    const auto result =
        noteSelection.applyPress(appStatus->selectedNotes.get(), orderedNoteIds(), noteId,
                                 EditorSelectionUtils::SelectionMode::Plain);
    syncNoteSelection(result.selection);
}

void PianoRollNoteEditor::updateDrawNote(const QPointF &viewportPosition) {
    const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize,
                                                      !appStatus->pianoRollQuantizeEnabled);
    const auto snappedEnd =
        NoteEditUtils::snapLocalDown(m_scene.localTickAt(viewportPosition) + m_scene.clip->start(),
                                     m_scene.clip->start(), step, appModel->timeline());
    drawEnd = drawStart + NoteEditUtils::lengthForSnappedEnd(drawStart, snappedEnd, step);
    publishNoteEditPreview();
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::updateRubberBandSelection(const QPointF &viewportPosition) {
    rubberBandEnd = m_scene.scenePositionAt(viewportPosition);
    auto selected = rubberBandBaseSelection;
    auto selection = QRectF(rubberBandStart, rubberBandEnd).normalized();
    if (m_scene.editMode == IntervalSelect) {
        selection.setTop(0.0);
        selection.setBottom(m_scene.sceneHeight());
    }
    for (const auto *note : m_scene.clip->notes()) {
        const QRectF rect(m_scene.viewport.tickToSceneX(note->localStart()),
                          m_scene.viewport.unitToSceneY(127 - note->keyIndex()),
                          note->length() * m_scene.pixelsPerTick(),
                          noteHeight * m_scene.verticalScale());
        if (selection.intersects(rect) && !selected.contains(note->id()))
            selected.append(note->id());
    }
    syncNoteSelection(selected);
    m_scene.scheduleSnapshot();
}

// A modifier change arrives with no pointer event, so the gesture replays its
// last known pointer position to refresh the preview.
void PianoRollNoteEditor::onModifierChange(const Qt::KeyboardModifiers modifiers) {
    if (interaction != Interaction::Move && interaction != Interaction::ResizeLeft &&
        interaction != Interaction::ResizeRight)
        return;
    updateInteractionDelta(m_scene.lastPointerPosition, modifiers);
    m_scene.scheduleSnapshot();
}

void PianoRollNoteEditor::updateInteractionDelta(const QPointF &position,
                                                 const Qt::KeyboardModifiers modifiers) {
    if (interaction == Interaction::None || interaction == Interaction::Draw)
        return;
    // Ctrl turns a move into a copy, the way the office suites do it: the
    // selected notes stay where they are and a duplicate follows the pointer.
    // Resizing has no duplicate form, so the flag only follows move gestures.
    copyDrag = interaction == Interaction::Move && modifiers.testFlag(Qt::ControlModifier);
    // Alt suspends snapping for the gesture, so the two combine: a Ctrl drag
    // parks the copies on unsnapped positions while Alt is held.
    dragModifiers = modifiers;
    if (!interactionMoved) {
        interactionMoved = true;
        QList<int> ids = interaction == Interaction::Move ? appStatus->selectedNotes.get()
                                                          : QList<int>{interactionNoteId};
        // The joint boundary drag moves the neighbor too, so its inference
        // cache is part of the same edit session
        if (interaction != Interaction::Move && jointResizeActive && !ids.contains(jointNeighborId))
            ids.append(jointNeighborId);
        beginNoteEditSession(ids);
    }
    const bool snapOff =
        !appStatus->pianoRollQuantizeEnabled || modifiers.testFlag(Qt::AltModifier);
    const auto step = TimelineSnapUtils::quantizeStep(appStatus->pianoRollQuantize, snapOff);
    interactionMinimumLength = step;
    const auto rawDelta = m_scene.localTickAt(position) - mouseDownTick;
    interactionDeltaKey = m_scene.keyAt(position) - mouseDownKey;

    if (interaction == Interaction::Move) {
        interactionDeltaTick = NoteEditUtils::moveDelta(rawDelta, step);
        int minimumKey = 127;
        int maximumKey = 0;
        int minimumStart = INT_MAX;
        bool found = false;
        for (const auto id : appStatus->selectedNotes.get()) {
            if (const auto *selectedNote = m_scene.clip->findNoteById(id)) {
                minimumKey = std::min(minimumKey, selectedNote->keyIndex());
                maximumKey = std::max(maximumKey, selectedNote->keyIndex());
                minimumStart = std::min(minimumStart, selectedNote->localStart());
                found = true;
            }
        }
        if (found) {
            interactionDeltaKey = std::clamp(interactionDeltaKey, -minimumKey, 127 - maximumKey);
            interactionDeltaTick =
                NoteResizeUtils::clampLeftMoveDelta(interactionDeltaTick, minimumStart);
        }
        updateAudition();
    } else if (interaction == Interaction::ResizeLeft) {
        const auto snappedTick =
            NoteEditUtils::snapLocalDown(m_scene.localTickAt(position) + m_scene.clip->start(),
                                         m_scene.clip->start(), step, appModel->timeline());
        if (jointResizeActive) {
            const auto *neighbor = m_scene.clip->findNoteById(jointNeighborId);
            interactionDeltaTick =
                neighbor ? NoteEditUtils::jointBoundaryDelta(neighbor->length(), interactionLength,
                                                             interactionStart, snappedTick, step)
                         : 0;
        } else {
            interactionDeltaTick = NoteEditUtils::leftResizeDelta(
                interactionStart, interactionLength, snappedTick, step);
        }
    } else if (interaction == Interaction::ResizeRight) {
        const auto snappedTick =
            NoteEditUtils::snapLocalNearest(m_scene.localTickAt(position) + m_scene.clip->start(),
                                            m_scene.clip->start(), step, appModel->timeline());
        if (jointResizeActive) {
            const auto *neighbor = m_scene.clip->findNoteById(jointNeighborId);
            interactionDeltaTick =
                neighbor ? NoteEditUtils::jointBoundaryDelta(interactionLength, neighbor->length(),
                                                             interactionStart + interactionLength,
                                                             snappedTick, step)
                         : 0;
        } else {
            interactionDeltaTick = NoteEditUtils::rightResizeDelta(
                interactionStart, interactionLength, snappedTick, step);
        }
    }
    publishNoteEditPreview();
}

void PianoRollNoteEditor::press(QMouseEvent *event) {
    auto *note = m_scene.editMode == Select ? noteForSelectionAt(event->position())
                                            : noteAt(event->position());
    if (m_scene.editMode == EraseNote) {
        beginErase(event->position());
        return;
    }
    if (m_scene.editMode == SplitNote) {
        updateSplitPreview(event->position());
        if (note && splitPreviewNoteId == note->id())
            (void) PianoRollUtils::splitNote(note->id(), splitPreviewTick + m_scene.clip->start());
        clearSplitPreview();
        return;
    }
    if (!noteEditingEnabled())
        return;
    if (m_scene.editMode == DrawNote) {
        syncNoteSelection({});
        noteSelection.clearAnchor();
        if (const auto *pronunciationNote = pronunciationAt(event->position())) {
            syncNoteSelection({pronunciationNote->id()});
            return;
        }
        if (!note) {
            beginDrawNote(event->position());
            return;
        }
    }
    if (!note) {
        noteSelection.clearAnchor();
        noteSelection.cancelPress();
        interaction = Interaction::RectSelect;
        rubberBandStart = m_scene.scenePositionAt(event->position());
        rubberBandEnd = rubberBandStart;
        rubberBandBaseSelection = event->modifiers().testFlag(Qt::ControlModifier)
                                      ? appStatus->selectedNotes.get()
                                      : QList<int>();
        syncNoteSelection(rubberBandBaseSelection);
        m_scene.scheduleSnapshot();
        return;
    }

    // Shift on a resize edge asks for the joint boundary drag: the timeline
    // neighbor on that side has to move with the boundary. A gapped or
    // overlapped neighbor cannot, so the press is refused entirely instead of
    // resizing one note apart from the other. Without a neighbor the plain
    // press path applies.
    const auto pressInteraction = noteInteractionAt(note, event->position());
    NoteAdjacencyUtils::EdgeNeighbor jointNeighbor;
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        const auto jointEdge = horizontalEdgeOf(pressInteraction);
        if (jointEdge != EditorResizeUtils::HorizontalEdge::None)
            jointNeighbor = NoteAdjacencyUtils::neighborForEdge(m_scene.clip, note, jointEdge);
    }
    if (jointNeighbor.neighbor && !jointNeighbor.exactlyAdjacent)
        return;

    const auto selectionResult = updateNoteSelection(
        note, jointNeighbor.neighbor ? Qt::KeyboardModifiers(Qt::NoModifier) : event->modifiers());
    if (!selectionResult.targetSelected)
        return;

    jointResizeActive = jointNeighbor.neighbor != nullptr;
    jointNeighborId = jointNeighbor.neighbor ? jointNeighbor.neighbor->id() : -1;
    interactionNoteId = note->id();
    interactionStart = note->localStart();
    interactionLength = note->length();
    interactionKey = note->keyIndex();
    mouseDownTick = m_scene.localTickAt(event->position());
    mouseDownKey = m_scene.keyAt(event->position());
    interaction = pressInteraction;
    interactionMoved = false;
    updateAudition();
    if (interaction == Interaction::ResizeLeft || interaction == Interaction::ResizeRight)
        m_scene.canvas->setCursor(Qt::SizeHorCursor);
    m_scene.scheduleSnapshot();
}

bool PianoRollNoteEditor::release() {
    if (noteErasing) {
        finishNoteErase(EditSessionEndReason::Commit);
        return false;
    }
    auto assignedCopies = false;
    if (interaction == Interaction::Draw) {
        const auto committed = PianoRollUtils::drawNote(drawStart, drawEnd - drawStart, drawKey);
        appStatus->pianoRollNoteEditPreview = {};
        finishNoteEditSession(committed ? EditSessionEndReason::Commit
                                        : EditSessionEndReason::Discard);
    } else if (interaction != Interaction::None && interaction != Interaction::RectSelect &&
               interactionNoteId >= 0) {
        if (interactionMoved && interaction == Interaction::Move && copyDrag) {
            // One command for the whole gesture: the copies land together
            // and one undo takes them back. A gesture that stayed on the
            // same tick and key changed nothing, so it creates no copy.
            if (interactionDeltaTick != 0 || interactionDeltaKey != 0) {
                const auto copies = clipController->onDuplicateNotes(
                    appStatus->selectedNotes.get(), interactionDeltaTick, interactionDeltaKey);
                if (!copies.isEmpty()) {
                    // Duplicating a selection replaces it with the copies it
                    // produced, so the next gesture grabs the new notes.
                    syncNoteSelection(copies);
                    assignedCopies = true;
                }
            }
        } else if (interactionMoved && interaction == Interaction::Move) {
            if (interactionDeltaTick != 0 || interactionDeltaKey != 0)
                clipController->onMoveNotes(appStatus->selectedNotes.get(), interactionDeltaTick,
                                            interactionDeltaKey);
        } else if (interactionMoved && interaction == Interaction::ResizeLeft &&
                   interactionDeltaTick != 0) {
            if (jointResizeActive) {
                clipController->onResizeNotesSharedBoundary(jointNeighborId, interactionNoteId,
                                                            interactionDeltaTick,
                                                            interactionMinimumLength);
            } else {
                clipController->onResizeNotesLeft({interactionNoteId}, interactionDeltaTick,
                                                  interactionMinimumLength);
            }
        } else if (interactionMoved && interaction == Interaction::ResizeRight &&
                   interactionDeltaTick != 0) {
            if (jointResizeActive) {
                clipController->onResizeNotesSharedBoundary(interactionNoteId, jointNeighborId,
                                                            interactionDeltaTick,
                                                            interactionMinimumLength);
            } else {
                clipController->onResizeNotesRight({interactionNoteId}, interactionDeltaTick,
                                                   interactionMinimumLength);
            }
        }
        appStatus->pianoRollNoteEditPreview = {};
        finishNoteEditSession(interactionMoved ? EditSessionEndReason::Commit
                                               : EditSessionEndReason::Discard);
    }
    if (!assignedCopies)
        syncNoteSelection(noteSelection.release(appStatus->selectedNotes.get(), interactionMoved));
    resetNoteInteraction();
    m_scene.scheduleSnapshot();
    return true;
}
