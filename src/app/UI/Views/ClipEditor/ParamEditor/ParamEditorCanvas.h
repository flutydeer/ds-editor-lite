#pragma once

#include "ParamEditorItem.h"
#include "UI/Views/Common/EditorTouchTarget.h"
#include "UI/Views/Common/EditorWheelController.h"

#include <QPointer>

class EditorPenController;
class EditorTouchController;

class ParamEditorCanvas final : public ParamEditorItem, public EditorTouchTarget, public EditorPenTarget {
    Q_OBJECT
public:
    ParamEditorCanvas(const ParamProperties &foreground, const ParamProperties &background,
                      QQuickItem *parent = nullptr);
    ~ParamEditorCanvas() override;
    void setEditorInputBlocked(bool blocked);

signals:
    void horizontalPanRequested(double deltaPixels, Qt::ScrollPhase phase);
    void horizontalZoomRequested(double centerTick, double scale);

private:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void bindNativeWindow();
    void cancelInput();
    void stopTouchViewportAnimation() override;
    Qt::Orientations panTouchViewportBy(QPointF deltaPixels, Qt::ScrollPhase phase) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;
    ContentHit touchContentAt(const QPointF &) const override { return ContentHit::None; }
    BlankDragAction touchBlankDragAction() const override;
    bool touchFingerEdits() const override;
    void cancelTouchPointerInteraction() override { interruptPointer(); }
    EditorPenEraser penEraserAction() const override { return ParamEditorItem::penEraserAction(); }
    void beginPenEraserStroke() override { ParamEditorItem::beginPenEraserStroke(); }
    void endPenEraserStroke() override { ParamEditorItem::endPenEraserStroke(); }
    void abortPenEraseStroke() override;

    QPointer<QQuickWindow> m_nativeWindow;
    QMetaObject::Connection m_nativeActivation;
    EditorTouchController *m_touch = nullptr;
    EditorPenController *m_pen = nullptr;
    bool m_editorInputBlocked = false;
    WheelInputController m_wheelInput;
    EditorWheelController m_wheel;
};
