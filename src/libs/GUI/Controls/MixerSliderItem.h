#pragma once

#include <QElapsedTimer>
#include <QQuickPaintedItem>

class MixerSliderItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Kind kind READ kind WRITE setKind NOTIFY kindChanged)
    Q_PROPERTY(double value READ value WRITE commit NOTIFY valueChanged)
    Q_PROPERTY(double modelValue READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(double minimumValue READ minimumValue NOTIFY kindChanged)
    Q_PROPERTY(double maximumValue READ maximumValue NOTIFY kindChanged)
    Q_PROPERTY(double stepSize READ stepSize NOTIFY kindChanged)
    Q_PROPERTY(double sliderPosition READ sliderPosition NOTIFY positionChanged)
    Q_PROPERTY(bool pressed READ isPressed NOTIFY pressedChanged)
    Q_PROPERTY(QColor trackInactiveColor MEMBER m_inactive NOTIFY colorsChanged)
    Q_PROPERTY(QColor trackActiveColor MEMBER m_active NOTIFY colorsChanged)
    Q_PROPERTY(QColor thumbFillColor MEMBER m_thumb NOTIFY colorsChanged)
    Q_PROPERTY(QColor thumbBorderColor MEMBER m_border NOTIFY colorsChanged)
    Q_PROPERTY(QPointF pixelOffset MEMBER m_pixelOffset NOTIFY colorsChanged)
public:
    enum Kind { Gain, Pan };
    Q_ENUM(Kind)
    explicit MixerSliderItem(QQuickItem *parent = nullptr);

    Kind kind() const {
        return m_kind;
    }

    void setKind(Kind kind);

    double value() const {
        return m_value;
    }

    double sliderPosition() const {
        return m_position;
    }

    double minimumValue() const;
    double maximumValue() const;
    double stepSize() const;
    bool isPressed() const {
        return m_pressed;
    }

    void setValue(double value);
    Q_INVOKABLE void resetValue();
    Q_INVOKABLE void step(int direction);
    Q_INVOKABLE void cancel();
signals:
    void kindChanged();
    void valueChanged(double value);
    void positionChanged();
    void pressedChanged();
    void colorsChanged();
    void previewed(double value);
    void committed(double value);
    void previewCancelled();

private:
    double bounded(double value) const;
    double positionAt(QPointF point) const;
    QPointF thumbCenter(double value) const;
    QRectF thumbRect() const;
    void setPositionValue(double value);
    void commit(double value);
    bool beginDrag(QPointF point, bool touch);
    void updateDrag(QPointF point);
    void finishDrag();
    void paint(QPainter *painter) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void keyPressEvent(QKeyEvent *event) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    Kind m_kind = Gain;
    double m_value = 0, m_position = 0;
    bool m_pressed = false, m_warpPending = false;
    QPointF m_offset, m_warpPoint, m_pixelOffset;
    QElapsedTimer m_previousTap, m_touchPressTime;
    QPointF m_touchStart, m_tapPosition;
    int m_touchId = -1;
    bool m_canTap = false;
    QColor m_inactive = QColor(22, 22, 22), m_active = QColor(155, 186, 255);
    QColor m_thumb = QColor(211, 214, 224), m_border = Qt::transparent;
};
