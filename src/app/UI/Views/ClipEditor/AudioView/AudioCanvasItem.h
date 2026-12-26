#pragma once

#include "AudioViewContent.h"
#include "UI/Views/Common/EditorCanvasItem.h"
#include "UI/Views/Common/EditorTouchTarget.h"
#include <lite/Core/SingletonRegistry.h>
#include <QFont>
#include <memory>

class QNativeGestureEvent;
class QWheelEvent;

class AudioCanvasItem final : public EditorCanvasItem, public EditorTouchTarget {
    Q_OBJECT

public:
    explicit AudioCanvasItem(QQuickItem *parent = nullptr);
    ~AudioCanvasItem() override;

    void setContent(const AudioViewContent &content);
    [[nodiscard]] const AudioViewContent &content() const;

    [[nodiscard]] double startTick() const;
    [[nodiscard]] double endTick() const;
    [[nodiscard]] double viewCenterTick() const;
    [[nodiscard]] double scaleX() const;
    [[nodiscard]] int horizontalBarValue() const;
    bool centerAt(double center);
    bool setTimeViewport(double center, double horizontalScale);
    void positionViewportAtContent();

public slots:
    void setHorizontalBarValue(int value);
    void setPlaybackPosition(double tick);
    void setLastPlaybackPosition(double tick);
    void onWheelHorScale(QWheelEvent *event);
    void onWheelHorScroll(QWheelEvent *event);

public:
    void setPresentationEnabled(bool enabled);
    void cancelNavigation();
    bool routeNativeGesture(QNativeGestureEvent *event);
    [[nodiscard]] QSizeF scrollContentSize() const;
    [[nodiscard]] QPointF scrollOffset() const;
    [[nodiscard]] QSizeF scrollSteps() const;
    void setScrollOffset(QPointF offset);

signals:
    void timeRangeChanged(double startTick, double endTick);
    void scaleChanged(double horizontal);
    void horizontalBarValueChanged(int value);
    void scrollMetricsChanged();

protected:
    bool event(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void updatePolish() override;
    void rebuildSnapshot(EditorCanvasFrame &frame) override;
    void appendPlaybackOverlay(QVector<EditorOverlayRect> &rects) const override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void stopTouchViewportAnimation() override;
    Qt::Orientations panTouchViewportBy(QPointF deltaPixels, Qt::ScrollPhase phase) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;
    [[nodiscard]] ContentHit touchContentAt(const QPointF &viewportPosition) const override;
    [[nodiscard]] BlankDragAction touchBlankDragAction() const override;
    [[nodiscard]] bool touchFingerEdits() const override;

private:
    void notifyViewportChanged();
    void applyTheme();
    void watchWindow(QQuickWindow *window);

    const SingletonRegistry::Context m_document;
    bool m_presentationEnabled = true;
    QMetaObject::Connection m_visibility;
    QMetaObject::Connection m_active;
    class Private;
    std::unique_ptr<Private> d;
};
