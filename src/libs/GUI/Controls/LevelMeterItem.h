#pragma once

#include <lite/GUI/Controls/LevelMeterViewModel.h>
#include <QQuickPaintedItem>
#include <QPointer>
#include <QFont>

class LevelMeterItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(double padding READ padding WRITE setPadding)
    Q_PROPERTY(double spacing READ spacing WRITE setSpacing)
    Q_PROPERTY(double clipIndicatorLength READ clipIndicatorLength WRITE setClipIndicatorLength)
    Q_PROPERTY(bool showValueWhenHover READ showValueWhenHover WRITE setShowValueWhenHover)
    Q_PROPERTY(QColor dimmedColor READ dimmedColor WRITE setDimmedColor)
    Q_PROPERTY(QColor clippedColor READ clippedColor WRITE setClippedColor)
    Q_PROPERTY(QColor safeColor READ safeColor WRITE setSafeColor)
    Q_PROPERTY(QColor warnColor READ warnColor WRITE setWarnColor)
    Q_PROPERTY(QColor criticalColor READ criticalColor WRITE setCriticalColor)
    Q_PROPERTY(QColor currentValueColor READ currentValueColor WRITE setCurrentValueColor)
    Q_PROPERTY(QColor peakHoldColor READ peakHoldColor WRITE setPeakHoldColor)
    Q_PROPERTY(QColor valueBackColor READ valueBackColor WRITE setValueBackColor)

    Q_PROPERTY(double peakValue READ peakValue NOTIFY peakValueChanged)
    Q_PROPERTY(LevelMeterViewModel *viewModel READ viewModel WRITE bindTo NOTIFY viewModelChanged)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor)
    Q_PROPERTY(qreal cornerRadius READ cornerRadius WRITE setCornerRadius)
    Q_PROPERTY(QColor surfaceUnderlay MEMBER m_underlay NOTIFY surfaceUnderlayChanged)
    Q_PROPERTY(QFont meterFont READ meterFont WRITE setMeterFont)
    Q_PROPERTY(QPointF inputOffset MEMBER m_inputOffset)
    Q_PROPERTY(QPointF pixelOffset READ pixelOffset WRITE setPixelOffset)

public:
    enum class MeterStyle { Segmented, Gradient };
    explicit LevelMeterItem(QQuickItem *parent = nullptr);
    void bindTo(LevelMeterViewModel *model);
    void hoverAt(QPointF position);
    void leaveBar();
    void pressAt(QPointF position, Qt::MouseButton button);
    [[nodiscard]] LevelMeterViewModel *viewModel() const;
    [[nodiscard]] double peakValue() const;
    double padding() const;
    void setPadding(double padding);
    double spacing() const;
    void setSpacing(double padding);
    double clipIndicatorLength() const;
    void setClipIndicatorLength(double padding);
    bool showValueWhenHover() const;
    void setShowValueWhenHover(bool on);
    QColor dimmedColor() const;
    void setDimmedColor(const QColor &color);
    QColor clippedColor() const;
    void setClippedColor(const QColor &color);
    QColor safeColor() const;
    void setSafeColor(const QColor &color);
    QColor warnColor() const;
    void setWarnColor(const QColor &color);
    QColor criticalColor() const;
    void setCriticalColor(const QColor &color);
    QColor currentValueColor() const;
    void setCurrentValueColor(const QColor &color);
    QColor peakHoldColor() const;
    void setPeakHoldColor(const QColor &color);
    QColor valueBackColor() const;
    void setValueBackColor(const QColor &color);

    QColor backgroundColor() const { return m_background; }
    void setBackgroundColor(const QColor &color);
    qreal cornerRadius() const { return m_radius; }
    void setCornerRadius(qreal radius);
    QFont meterFont() const { return m_font; }
    void setMeterFont(const QFont &font);

    QPointF pixelOffset() const {
        return m_pixelOffset;
    }

    void setPixelOffset(QPointF offset);

signals:
    void surfaceUnderlayChanged();
    void viewModelChanged();
    void clipResetRequested();
    void peakValueChanged(double dB);

private:
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void updateLayout();
    void refreshLevels();
    void paint(QPainter *painter) override;
    void mousePressEvent(QMouseEvent *event) override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void drawSegmentedBar(QPainter &painter, const QRectF &rect, double level) const;
    void drawGradientBar(QPainter &painter, const QRectF &rect, double level) const;
    void drawPeakHold(QPainter &painter, const QRectF &rect, double level) const;
    static QString gainValueToString(double gain);

    struct Channel {
        double level = 0;
        double peak = 0;
        bool clipped = false;
    };
    Channel m_left;
    Channel m_right;
    QColor m_background = Qt::transparent;
    QColor m_underlay;
    qreal m_radius = 0;
    QFont m_font;
    QPointF m_pixelOffset;
    QPointF m_inputOffset;
    double m_padding = 8;
    double m_spacing = 1;
    double m_clipIndicatorLength = 6;
    bool m_showValueWhenHover = true;
    QColor m_colorDimmed = {41, 44, 54};
    QColor m_colorClipped = {255, 155, 157};
    QColor m_colorSafe = {155, 224, 255};
    QColor m_colorWarn = {155, 255, 174};
    QColor m_colorCritical = {255, 224, 155};
    QColor m_colorCurrentValue = {211, 214, 224};
    QColor m_colorPeakHold = {211, 214, 224};
    QColor m_colorValueBack = {33, 36, 43, 192};
    double m_peakHoldWidth = 1.2;

    MeterStyle m_style = MeterStyle::Gradient;
    const double m_safeThreshold = 0.707946;
    const double m_warnThreshold = 0.891251;
    const double m_safeThresholdAlt = 0.501187;

    QPointer<LevelMeterViewModel> m_viewModel;

    QRectF paddedRect;
    double channelWidth = 0;
    double channelTop = 0;
    double channelLength = 0;
    double mouseY = 0;
    bool m_mouseOnBar = false;
    QString m_currentValueText;
};
