#include "PianoRollScene.h"
#include "UI/Views/Common/EditorPointerUtils.h"
#include "PianoRollCanvasItem.h"
#include "PianoRollCoord.h"
#include "Global/AppGlobal.h"
#include "UI/Views/Common/EditorPenController.h"
#include <lite/ProjectModel/AppModel/Note.h>
#include <algorithm>

using namespace ClipEditorGlobal;

PianoRollScene::PianoRollScene(PianoRollCanvasItem *item) : canvas(item), viewport(nullptr) {
    viewport.setPixelsPerQuarterNote(pixelsPerQuarterNote);
    viewport.setScaleBounds(0.01, 5.0, 0.5, 8.0);
    viewport.setEnsureContentFillsViewport(true, true);
    viewport.setVerticalContent(128.0, noteHeight);
}

EditorPenEraser PianoRollScene::penEraserAction() const {
    return clip ? EditorPenPolicy::pianoRoll(editMode) : EditorPenEraser::Unsupported;
}

double PianoRollScene::horizontalScale() const {
    return viewport.horizontalScale();
}

double PianoRollScene::verticalScale() const {
    return viewport.verticalScale();
}

double PianoRollScene::horizontalOffset() const {
    return viewport.horizontalOffset();
}

double PianoRollScene::verticalOffset() const {
    return viewport.verticalOffset();
}

QSizeF PianoRollScene::scrollContentSize() const {
    return clip ? QSizeF(sceneWidth(), sceneHeight()) : canvas->size();
}

int PianoRollScene::effectiveSceneLength() const {
    return (clip ? clip->length() : 0) + sceneLengthExtension;
}

void PianoRollScene::setSceneLengthExtension(const int ticks) {
    const auto extension = std::max(0, ticks);
    if (sceneLengthExtension == extension)
        return;
    sceneLengthExtension = extension;
    viewport.setContentTickRange(0.0, effectiveSceneLength());
}

double PianoRollScene::startTick() const {
    return (clip ? clip->start() : 0) + viewport.startTick();
}

double PianoRollScene::endTick() const {
    return (clip ? clip->start() : 0) + viewport.endTick();
}

double PianoRollScene::topKeyIndex() const {
    return 127.0 - viewport.topUnit();
}

double PianoRollScene::bottomKeyIndex() const {
    return 127.0 - viewport.bottomUnit();
}

double PianoRollScene::centerKeyIndex() const {
    return PianoRollCoord::centerYToKeyIndex(viewport.state().centerUnit, 1.0);
}

QPointF PianoRollScene::scenePositionAt(const QPointF &viewportPosition) const {
    return viewport.viewportToScene(viewportPosition);
}

int PianoRollScene::keyAt(const QPointF &viewportPosition) const {
    const auto scene = viewport.viewportToScene(viewportPosition);
    return PianoRollCoord::keyForRow(viewport.sceneYToUnit(scene.y()));
}

double PianoRollScene::localTickAt(const QPointF &viewportPosition) const {
    return viewport.sceneXToTick(viewport.viewportToScene(viewportPosition).x());
}

// The erase action of the pen stroke in flight, or Unsupported when no pen
// erase stroke is running. The intent is process wide, so the armed tool
// has to answer for itself: only a tool that can erase sees anything.
EditorPenEraser PianoRollScene::penEraseIntent() const {
    if (!EditorPointer::isPenEraseIntentActive())
        return EditorPenEraser::Unsupported;
    return penEraserAction();
}

QFont PianoRollScene::lyricFont() const {
    QFont font;
    font.setPixelSize(std::max(1, noteFontPixelSize));
    return font;
}

QRectF PianoRollScene::noteViewportRect(const Note *note) const {
    if (!note)
        return {};
    return noteSceneRect(note).translated(-viewport.offset());
}

void PianoRollScene::scheduleSnapshot() const {
    canvas->requestSnapshot();
}

QRectF PianoRollScene::noteSceneRect(const Note *note) const {
    if (!note)
        return {};
    return noteSceneRect({note->id(), note->localStart(), note->length(), note->keyIndex()});
}

QRectF PianoRollScene::noteSceneRect(const EditorPreview::Note &note) const {
    return {viewport.tickToSceneX(note.rStart), viewport.unitToSceneY(127 - note.keyIndex),
            note.length * pixelsPerTick(), noteHeight * verticalScale()};
}

QList<QRectF> PianoRollScene::focusSceneRects(const HistoryFocus &focus) const {
    QList<QRectF> targets;
    for (const auto id : focus.objectIds) {
        if (const auto *note = clip->findNoteById(id))
            targets.append(noteSceneRect(note));
    }
    if (!targets.isEmpty())
        return targets;

    const auto offset = focus.ticksAreLocal ? 0 : clip->start();
    const auto add = [&](double start, double end, double lowKey, double highKey) {
        const auto left = viewport.tickToSceneX(start - offset);
        const auto right = viewport.tickToSceneX(end - offset);
        const auto top = viewport.unitToSceneY(127.0 - highKey);
        const auto bottom = viewport.unitToSceneY(128.0 - lowKey);
        targets.append(QRectF(left, top, std::max(1.0, right - left), bottom - top));
    };
    if (!focus.fallbackSpans.isEmpty()) {
        for (const auto &span : focus.fallbackSpans)
            add(span.tickStart, span.tickEnd, span.row, span.row);
    } else {
        add(focus.tickStart, focus.tickEnd, focus.valueStart, focus.valueEnd);
    }
    return targets;
}

double PianoRollScene::pixelsPerTick() const {
    return pixelsPerQuarterNote * horizontalScale() / AppGlobal::ticksPerQuarterNote;
}

double PianoRollScene::sceneWidth() const {
    return clip ? viewport.tickToSceneX(effectiveSceneLength()) : canvas->width();
}

double PianoRollScene::sceneHeight() const {
    return viewport.unitToSceneY(128.0);
}
