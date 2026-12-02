#ifndef ANCHOROVERLAYVIEW_H
#define ANCHOROVERLAYVIEW_H

#include "AnchorOverlayPainter.h"
#include "UI/Views/Common/TimeOverlayView.h"

class AnchorOverlayView : public TimeOverlayView, public AnchorOverlayPainter {
    Q_OBJECT
public:
    AnchorOverlayView(ValueMapper valueToSceneY, ValueMapper sceneYToValue);

private:
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override;
    void updateRectAndPos() override;

    void invalidateAnchors() override {
        update();
    }
};

#endif // ANCHOROVERLAYVIEW_H
