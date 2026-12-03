#include "SettingsControlStroke.h"
#include <QCoreApplication>
#include <QPainter>
#include <QQuickWindow>
#include <qqml.h>

static void registerSettingsControlStroke() {
    qmlRegisterType<SettingsControlStroke>("DsEditor.Options", 1, 0, "SettingsControlStroke");
}
Q_COREAPP_STARTUP_FUNCTION(registerSettingsControlStroke)

SettingsControlStroke::SettingsControlStroke(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setSmooth(false);
    connect(this, &SettingsControlStroke::inkChanged, this, &QQuickItem::update);
}

void SettingsControlStroke::paint(QPainter *p) {
    const qreal dpr = window() ? float(window()->effectiveDevicePixelRatio()) : 1;
    const auto transform = p->deviceTransform();
    if (transform.m11() > 0 && transform.m22() > 0)
        p->scale(dpr / transform.m11(), dpr / transform.m22());
    p->translate(m_offset);
    p->setRenderHint(QPainter::Antialiasing);
    const qreal center = int(height()) / 2;
    if (m_kind == Divider) {
        p->setPen(QPen(m_inactive, 1, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(0, center), QPointF(width(), center));
        return;
    }
    if (m_kind == Switch) {
        constexpr qreal padding = 4;
        const qreal radius = (center - padding) / 2;
        const QPointF left(padding + radius + 1, center);
        const QPointF right(width() - 1 - padding - radius, center);
        const int amount = qRound(m_position * 255);
        const int mix = qBound(0, amount, 255);
        const qreal trackHeight = height() - padding * 2;
        if (amount != 255) {
            p->setPen(QPen(m_inactive, trackHeight, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(left, right);
        }
        QColor track = m_active;
        track.setAlpha(mix * track.alpha() / 255);
        p->setPen(QPen(track, trackHeight, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(left, right);
        const auto channel = [mix](int off, int on) { return off + (on - off) * mix / 255; };
        const QColor thumb(
            channel(m_thumb.red(), m_thumbOn.red()), channel(m_thumb.green(), m_thumbOn.green()),
            channel(m_thumb.blue(), m_thumbOn.blue()), channel(m_thumb.alpha(), m_thumbOn.alpha()));
        p->setPen(Qt::NoPen);
        p->setBrush(thumb);
        p->drawEllipse(QPointF(left.x() + amount * (right.x() - left.x()) / 255, center),
                       radius * m_thumbScale, radius * m_thumbScale);
        return;
    }

    const qreal length = width() - 2 * center;
    const auto at = [&](qreal normalized) {
        return QPointF(center + int(length * normalized), center);
    };
    const int thickness = int(height()) / 3;
    p->setPen(QPen(m_inactive, thickness, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(QPointF(center, center), QPointF(width() - 1 - center, center));
    p->setPen(QPen(m_active, thickness, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(at(m_start), at(m_position));
    const qreal penWidth = center * m_thumbScale;
    const qreal radius = center - penWidth;
    p->setPen(QPen(m_border, penWidth));
    p->setBrush(m_thumb);
    p->drawEllipse(at(m_position), radius, radius);
}
