#pragma once

#include "Interface/IAtomicAction.h"
#include "UI/Views/Common/EditorPenTarget.h"
#include <QPointF>

class QMouseEvent;

// Native Quick delivery and synthetic pen/touch events share one active editing target.
class ParamEditorTarget : public IAtomicAction {
public:
    virtual void mousePressEvent(QMouseEvent *event) = 0;
    virtual void mouseMoveEvent(QMouseEvent *event) = 0;
    virtual void mouseReleaseEvent(QMouseEvent *event) = 0;
    virtual void mouseDoubleClickEvent(QMouseEvent *event) = 0;
    virtual void mouseUngrabEvent() = 0;
    virtual void hoverAt(const QPointF &position, const QPointF &globalPosition) = 0;
    virtual void clearHover() = 0;
    virtual bool handleEditorKey(int key, bool activate) = 0;
    virtual void showContextMenu(const QPointF &position, const QPoint &globalPosition) = 0;
    virtual void deleteSelection() = 0;
    virtual void interruptPointer() = 0;
    virtual bool fingerEditingEnabled() const = 0;
    virtual EditorPenEraser penEraserAction() const = 0;
    virtual bool setValueViewport(double centerRatio, double verticalScale) = 0;
};
