#ifndef PARAMEDITORGRAPHICSVIEW_H
#define PARAMEDITORGRAPHICSVIEW_H

#include "ParamEditorItem.h"
#include "UI/Views/Common/EditorTouchTarget.h"
#include "UI/Views/Common/EditorWheelController.h"

#include <QQuickWidget>

class EditorPenController;
class EditorTouchController;
class QuickWidgetPresentation;

class ParamEditorGraphicsView final : public QQuickWidget,
                                      public IAtomicAction,
                                      public EditorTouchTarget,
                                      public EditorPenTarget {
    Q_OBJECT
    Q_PROPERTY(QColor paramGraduateColor READ paramGraduateColor WRITE setParamGraduateColor)
    Q_PROPERTY(QColor paramOriginalCurveColor READ paramOriginalCurveColor WRITE
                   setParamOriginalCurveColor)
    Q_PROPERTY(
        QColor paramEditedCurveColor READ paramEditedCurveColor WRITE setParamEditedCurveColor)
    Q_PROPERTY(bool paramUseTrackColorForEditedCurve READ paramUseTrackColorForEditedCurve WRITE
                   setParamUseTrackColorForEditedCurve)
    Q_PROPERTY(QColor paramBackgroundLayerColor READ paramBackgroundLayerColor WRITE
                   setParamBackgroundLayerColor)
    Q_PROPERTY(QColor anchorColor READ anchorColor WRITE setAnchorColor)
    Q_PROPERTY(QColor anchorSelectedColor READ anchorSelectedColor WRITE setAnchorSelectedColor)
    Q_PROPERTY(QColor anchorCurveColor READ anchorCurveColor WRITE setAnchorCurveColor)
    Q_PROPERTY(QColor anchorPreviewColor READ anchorPreviewColor WRITE setAnchorPreviewColor)

public:
    ParamEditorGraphicsView(const ParamProperties &foreground, const ParamProperties &background,
                            QWidget *parent = nullptr);
    ~ParamEditorGraphicsView() override;
    void setEditorInputBlocked(bool blocked);
    void attachQuickPresentation(QQuickItem *slot);

    ParamEditorItem *canvasItem() const {
        return m_item;
    }

    ParamCurveModel *foregroundLayer() const {
        return m_item->foregroundLayer();
    }

    SpeakerMixEditorView *speakerMixView() const {
        return m_item->speakerMixView();
    }

    QWidget *viewport() {
        return this;
    }

    QRectF visibleRect() const {
        return m_item->visibleRect();
    }

    QPointF mapToScene(QPointF point) const {
        return point + visibleRect().topLeft();
    }

    QPoint mapFromScene(QPointF point) const {
        return (point - visibleRect().topLeft()).toPoint();
    }

    double startTick() const {
        return m_item->startTick();
    }

    double endTick() const {
        return m_item->endTick();
    }

    double scaleX() const {
        return m_item->scaleX();
    }

    int horizontalBarValue() const {
        return m_item->horizontalBarValue();
    }

    void setScaleX(double scale) {
        m_item->setScaleX(scale);
    }

    void setHorizontalBarValue(int pixels) {
        m_item->setHorizontalBarValue(pixels);
    }

    void setViewportStartTick(double tick) {
        m_item->setViewportStartTick(tick);
    }

    void setViewportCenterAtTick(double tick) {
        m_item->setViewportCenterAtTick(tick);
    }

    bool setViewportScale(double horizontal, double vertical) {
        return m_item->setViewportScale(horizontal, vertical);
    }

    void setPlaybackPosition(double tick) {
        m_item->setPlaybackPosition(tick);
    }

    void setLastPlaybackPosition(double tick) {
        m_item->setLastPlaybackPosition(tick);
    }

    void setDataContext(SingingClip *clip) {
        m_item->setDataContext(clip);
    }

    void discardAction() override {
        m_item->discardAction();
    }

    void commitAction() override {
        m_item->commitAction();
    }

    void setEditMode(ParamEditorEditMode mode) {
        m_item->setEditMode(mode);
    }

    ParamEditorEditMode editMode() const {
        return m_item->editMode();
    }

    std::pair<double, double> normalizedValueViewport() const {
        return m_item->normalizedValueViewport();
    }

    bool setValueViewport(double centerRatio, double verticalScale) {
        return m_item->setValueViewport(centerRatio, verticalScale);
    }

    void setForegroundBaseCurveVisible(bool visible) {
        m_item->setForegroundBaseCurveVisible(visible);
    }

    void setBackgroundBaseCurveVisible(bool visible) {
        m_item->setBackgroundBaseCurveVisible(visible);
    }

    void setForeground(ParamInfo::Name name, const ParamProperties &properties) {
        m_item->setForeground(name, properties);
    }

    void setBackground(ParamInfo::Name name, const ParamProperties &properties) {
        m_item->setBackground(name, properties);
    }

    void deleteSelection() {
        m_item->deleteSelection();
    }

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void horizontalPanRequested(double deltaPixels);
    void horizontalZoomRequested(double centerTick, double scale);
    void sizeChanged(QSize size);

private:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void bindNativeWindow();
    void updateWidgetHover(const QPointF &position);
    void interruptPointer();
    void stopTouchViewportAnimation() override;
    void panTouchViewportBy(const QPointF &deltaPixels) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;

    ContentHit touchContentAt(const QPointF &) const override {
        return ContentHit::None;
    }

    BlankDragAction touchBlankDragAction() const override {
        return touchFingerEdits() ? BlankDragAction::SyntheticMouse : BlankDragAction::Pan;
    }

    bool touchFingerEdits() const override {
        return m_item->fingerEditingEnabled();
    }

    void cancelTouchPointerInteraction() override {
        m_item->interruptPointer();
    }

    EditorPenEraser penEraserAction() const override {
        return m_item->penEraserAction();
    }

    void beginPenEraserStroke() override {
        m_item->beginPenEraserStroke();
    }

    void endPenEraserStroke() override {
        m_item->endPenEraserStroke();
    }

    void abortPenEraseStroke() override {
        discardAction();
        endPenEraserStroke();
    }

    QColor paramGraduateColor() const {
        return m_item->paramGraduateColor();
    }

    void setParamGraduateColor(const QColor &color) {
        m_item->setParamGraduateColor(color);
    }

    QColor paramOriginalCurveColor() const {
        return m_item->paramOriginalCurveColor();
    }

    void setParamOriginalCurveColor(const QColor &color) {
        m_item->setParamOriginalCurveColor(color);
    }

    QColor paramEditedCurveColor() const {
        return m_item->paramEditedCurveColor();
    }

    void setParamEditedCurveColor(const QColor &color) {
        m_item->setParamEditedCurveColor(color);
    }

    bool paramUseTrackColorForEditedCurve() const {
        return m_item->paramUseTrackColorForEditedCurve();
    }

    void setParamUseTrackColorForEditedCurve(bool on) {
        m_item->setParamUseTrackColorForEditedCurve(on);
    }

    QColor paramBackgroundLayerColor() const {
        return m_item->paramBackgroundLayerColor();
    }

    void setParamBackgroundLayerColor(const QColor &color) {
        m_item->setParamBackgroundLayerColor(color);
    }

    QColor anchorColor() const {
        return m_item->anchorColor();
    }

    void setAnchorColor(const QColor &color) {
        m_item->setAnchorColor(color);
    }

    QColor anchorSelectedColor() const {
        return m_item->anchorSelectedColor();
    }

    void setAnchorSelectedColor(const QColor &color) {
        m_item->setAnchorSelectedColor(color);
    }

    QColor anchorCurveColor() const {
        return m_item->anchorCurveColor();
    }

    void setAnchorCurveColor(const QColor &color) {
        m_item->setAnchorCurveColor(color);
    }

    QColor anchorPreviewColor() const {
        return m_item->anchorPreviewColor();
    }

    void setAnchorPreviewColor(const QColor &color) {
        m_item->setAnchorPreviewColor(color);
    }

    ParamEditorItem *m_item = nullptr;
    QuickWidgetPresentation *m_presentation = nullptr;
    QPointer<QQuickWindow> m_nativeWindow;
    QMetaObject::Connection m_nativeActivation;
    EditorTouchController *m_touch = nullptr;
    bool m_editorInputBlocked = false;
    EditorPenController *m_pen = nullptr;
    WheelInputController m_wheelInput;
    EditorWheelController m_wheel;
};

#endif // PARAMEDITORGRAPHICSVIEW_H
