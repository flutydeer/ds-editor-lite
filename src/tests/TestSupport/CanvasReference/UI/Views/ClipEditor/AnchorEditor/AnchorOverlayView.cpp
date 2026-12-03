#include "AnchorOverlayView.h"

#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <QPainter>

AnchorOverlayView::AnchorOverlayView(ValueMapper valueToSceneY, ValueMapper sceneYToValue)
    : AnchorOverlayPainter(std::move(valueToSceneY), std::move(sceneYToValue)) {
    setPixelsPerQuarterNote(ClipEditorGlobal::pixelsPerQuarterNote);
    setTransparentMouseEvents(true);
}

void AnchorOverlayView::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) {
    drawAnchors(painter, painter->device()->devicePixelRatioF());
}

void AnchorOverlayView::updateRectAndPos() {
    setPos(visibleRect().topLeft());
    setRect(QRectF({}, visibleRect().size()));
    setAnchorViewport(visibleRect(), itemXPerTick());
}
