#include "CommonParamEditorView.h"

#include "ClipEditorGlobal.h"
#include "PianoRoll/NoteView.h"
#include <QCursor>
#include <QGraphicsScene>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>

CommonParamEditorView::CommonParamEditorView(const ParamProperties &properties)
    : ParamCurveLayer(properties) {
    setAcceptHoverEvents(true);
    setPixelsPerQuarterNote(ClipEditorGlobal::pixelsPerQuarterNote);
}

void CommonParamEditorView::updateRectAndPos() {
    setPos(visibleRect().topLeft());
    setRect(QRectF({}, visibleRect().size()));
    ParamCurveLayer::setGeometry(visibleRect(), itemXPerTick(),
                                 scene() ? scene()->height() : visibleRect().height());
}

void CommonParamEditorView::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) {
    draw(painter, painter->device()->devicePixelRatioF());
}

void CommonParamEditorView::applyCurveCursor(std::optional<Qt::CursorShape> shape) {
    if (shape)
        setCursor(*shape);
    else
        unsetCursor();
}

int CommonParamEditorView::curveTrackColorIndex() const {
    return NoteView::trackColorIndex();
}

void CommonParamEditorView::notifyEdit(EditNotification stage) {
    switch (stage) {
        case EditNotification::Started:
            emit editStarted();
            break;
        case EditNotification::Committed:
            emit editCommitted();
            break;
        case EditNotification::Discarded:
            emit editDiscarded();
            break;
    }
}

void CommonParamEditorView::mousePressEvent(QGraphicsSceneMouseEvent *event) {
    if (transparentMouseEvents()) {
        TimeOverlayView::mousePressEvent(event);
        return;
    }
    pressAt(event->pos(), event->button());
    event->accept();
}

void CommonParamEditorView::mouseMoveEvent(QGraphicsSceneMouseEvent *event) {
    moveAt(event->pos());
}

void CommonParamEditorView::mouseReleaseEvent(QGraphicsSceneMouseEvent *event) {
    releaseAt(event->pos(), event->button());
}

void CommonParamEditorView::hoverMoveEvent(QGraphicsSceneHoverEvent *event) {
    hoverAt(event->pos());
    TimeOverlayView::hoverMoveEvent(event);
}

void CommonParamEditorView::hoverLeaveEvent(QGraphicsSceneHoverEvent *event) {
    leave();
    TimeOverlayView::hoverLeaveEvent(event);
}

bool CommonParamEditorView::sceneEvent(QEvent *event) {
    if (event->type() == QEvent::UngrabMouse)
        ungrab();
    return TimeOverlayView::sceneEvent(event);
}
