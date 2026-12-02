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
    Q_PROPERTY(QColor laneBackgroundColor READ laneBackgroundColor WRITE setLaneBackgroundColor)
    Q_PROPERTY(QColor laneSeparatorColor READ laneSeparatorColor WRITE setLaneSeparatorColor)
    Q_PROPERTY(QColor waveformCenterLineColor READ waveformCenterLineColor WRITE
                   setWaveformCenterLineColor)
    Q_PROPERTY(
        QColor clipRangeOverlayColor READ clipRangeOverlayColor WRITE setClipRangeOverlayColor)
    Q_PROPERTY(QColor barLineColor READ barLineColor WRITE setBarLineColor)
    Q_PROPERTY(QColor beatLineColor READ beatLineColor WRITE setBeatLineColor)
    Q_PROPERTY(QColor commonLineColor READ commonLineColor WRITE setCommonLineColor)
    Q_PROPERTY(
        QColor playPosIndicatorColor READ playPosIndicatorColor WRITE setPlayPosIndicatorColor)
    Q_PROPERTY(QColor lastPlayPosIndicatorColor READ lastPlayPosIndicatorColor WRITE
                   setLastPlayPosIndicatorColor)
    Q_PROPERTY(QColor emptyViewBackgroundColor READ emptyViewBackgroundColor WRITE
                   setEmptyViewBackgroundColor)

public:
    enum class ThemeSource { ApplicationPalette, HostProperties };
    explicit AudioCanvasItem(QQuickItem *parent = nullptr,
                             ThemeSource theme = ThemeSource::ApplicationPalette);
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
    void setCanvasFont(const QFont &font);
    void setRasterOrigin(const QPointF &origin);
    void setPresentationEnabled(bool enabled);
    void cancelNavigation();
    bool routeNativeGesture(QNativeGestureEvent *event);
    [[nodiscard]] QSizeF scrollContentSize() const;
    [[nodiscard]] QPointF scrollOffset() const;

    QColor laneBackgroundColor() const;
    void setLaneBackgroundColor(const QColor &color);
    QColor laneSeparatorColor() const;
    void setLaneSeparatorColor(const QColor &color);
    QColor waveformCenterLineColor() const;
    void setWaveformCenterLineColor(const QColor &color);
    QColor clipRangeOverlayColor() const;
    void setClipRangeOverlayColor(const QColor &color);
    QColor barLineColor() const;
    void setBarLineColor(const QColor &color);
    QColor beatLineColor() const;
    void setBeatLineColor(const QColor &color);
    QColor commonLineColor() const;
    void setCommonLineColor(const QColor &color);
    QColor playPosIndicatorColor() const;
    void setPlayPosIndicatorColor(const QColor &color);
    QColor lastPlayPosIndicatorColor() const;
    void setLastPlayPosIndicatorColor(const QColor &color);
    QColor emptyViewBackgroundColor() const;
    void setEmptyViewBackgroundColor(const QColor &color);

signals:
    void timeRangeChanged(double startTick, double endTick);
    void scaleChanged(double horizontal);
    void horizontalBarValueChanged(int value);
    void scrollMetricsChanged();

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void updatePolish() override;
    void rebuildSnapshot(EditorRhiFrameData &frame) override;
    void appendPlaybackOverlay(QVector<EditorRhiOverlayRect> &rects) const override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void stopTouchViewportAnimation() override;
    void panTouchViewportBy(const QPointF &deltaPixels) override;
    void zoomTouchViewportBy(double horizontalFactor, double verticalFactor,
                             const QPointF &anchor) override;
    [[nodiscard]] ContentHit touchContentAt(const QPointF &viewportPosition) const override;
    [[nodiscard]] BlankDragAction touchBlankDragAction() const override;
    [[nodiscard]] bool touchFingerEdits() const override;

private:
    void notifyViewportChanged();
    void applyTheme();
    void watchWindow(QQuickWindow *window);
    [[nodiscard]] qreal deviceScale() const;
    [[nodiscard]] QSize physicalViewportSize() const;
    [[nodiscard]] QPointF physicalWindowOffset() const;

    const SingletonRegistry::Context m_document;
    QFont m_font;
    QPointF m_hostOrigin;
    bool m_presentationEnabled = true;
    QMetaObject::Connection m_visibility;
    QMetaObject::Connection m_active;
    class Private;
    std::unique_ptr<Private> d;
};
