#ifndef CHORUSKIT_LEVELMETER_H
#define CHORUSKIT_LEVELMETER_H

#include <QQuickWidget>

class LevelMeterItem;
class LevelMeterViewModel;

class LevelMeter : public QQuickWidget {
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

    Q_PROPERTY(QColor backgroundColor READ backgroundColor WRITE setBackgroundColor)
    Q_PROPERTY(qreal cornerRadius READ cornerRadius WRITE setCornerRadius)

public:
    enum class MeterStyle { Segmented, Gradient };
    explicit LevelMeter(QWidget *parent = nullptr);
    void bindTo(LevelMeterViewModel *viewModel);
    [[nodiscard]] LevelMeterViewModel *viewModel() const;
    [[nodiscard]] double peakValue() const;

signals:
    void clipResetRequested();
    void peakValueChanged(double value);

private:
    bool event(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;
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

    QColor backgroundColor() const;
    void setBackgroundColor(const QColor &color);
    qreal cornerRadius() const;
    void setCornerRadius(qreal radius);
    LevelMeterItem *m_item;
};

#endif // CHORUSKIT_LEVELMETER_H
