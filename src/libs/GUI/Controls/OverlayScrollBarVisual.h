#pragma once

#include <lite/GUI/Animation/IAnimatable.h>
#include <QTimer>
#include <QVariantAnimation>
#include <functional>

class QPainter;

class OverlayScrollBarVisual : public IAnimatable {
public:
    explicit OverlayScrollBarVisual(QObject *owner, std::function<void()> repaint);
    static constexpr int thickness = 16;
    static constexpr int margin = 4;
    static QRectF handleRect(Qt::Orientation axis, const QSize &size, int minimum, int maximum,
                             int page, int value, qreal expansion);
    void paintHandle(QPainter &painter, Qt::Orientation axis, const QSize &size, int minimum,
                     int maximum, int page, int value) const;
    void setHovered(bool hovered);
    void setHandlePressed(bool pressed);
    void showActivity();

    [[nodiscard]] bool handlePressed() const {
        return m_pressed;
    }

    [[nodiscard]] qreal handleVisibility() const {
        return m_visibility;
    }

    [[nodiscard]] bool handleHasFaded() const {
        // The first frame of a fade-in can still have zero opacity.
        return !m_idleVisible && !m_hovered && !m_pressed && m_visibility == 0;
    }

    [[nodiscard]] QColor handleColor() const {
        return m_color;
    }

    void setHandleColor(const QColor &color);

protected:
    void afterSetAnimationEnabled(bool) override;
    void afterSetTimeScale(double) override;

private:
    void updateActivity();
    void updateVisibility(bool restart = false);
    void animate(QVariantAnimation &animation, qreal &progress, bool target, int duration,
                 bool restart = false);
    std::function<void()> m_repaint;
    QVariantAnimation m_expansionAnimation;
    QVariantAnimation m_visibilityAnimation;
    QTimer m_hideTimer;
    QColor m_color = Qt::white;
    qreal m_expansion = 0;
    qreal m_visibility = 0;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_idleVisible = false;
};
