#ifndef COMMONPARAMEDITORVIEW_H
#define COMMONPARAMEDITORVIEW_H

#include "UI/Views/ClipEditor/ParamEditor/ParamCurveLayer.h"
#include "UI/Views/Common/TimeOverlayView.h"

class CommonParamEditorView : public TimeOverlayView, public ParamCurveLayer {
    Q_OBJECT

public:
    explicit CommonParamEditorView(const ParamProperties &properties);

signals:
    void editStarted();
    void editCommitted();
    void editDiscarded();
    void editCompleted(const QList<DrawCurve *> &curves);

private:
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override;
    void updateRectAndPos() override;

    void invalidateCurves() override {
        update();
    }

    void applyCurveCursor(std::optional<Qt::CursorShape> shape) override;

    bool backgroundLayer() const override {
        return transparentMouseEvents();
    }

    int curveTrackColorIndex() const override;
    void notifyEdit(EditNotification stage) override;

    void publishEdit(const QList<DrawCurve *> &curves) override {
        emit editCompleted(curves);
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
    void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
    bool sceneEvent(QEvent *event) override;
};

#endif // COMMONPARAMEDITORVIEW_H
