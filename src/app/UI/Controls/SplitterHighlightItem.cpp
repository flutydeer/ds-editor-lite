#include "SplitterHighlightItem.h"

#include <QCoreApplication>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QtQml/qqml.h>

#include <lite/GUI/Animation/AnimationUtils.h>

namespace {
    void registerSplitterHighlightItem() {
        qmlRegisterType<SplitterHighlightItem>("DsEditor.Controls", 1, 0, "SplitterHighlight");
    }
}
Q_COREAPP_STARTUP_FUNCTION(registerSplitterHighlightItem)

SplitterHighlightItem::SplitterHighlightItem(QQuickItem *parent) : QQuickItem(parent) {
    setFlag(ItemHasContents);
    setFlag(ItemObservesViewport);
    m_animation.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_animation, &QVariantAnimation::valueChanged, this,
            [this](const QVariant &value) { setProgress(value.toReal()); });
    connect(this, &SplitterHighlightItem::colorChanged, this, &QQuickItem::update);

    auto *theme = ThemeManager::instance();
    const auto refreshColor = [this, theme] {
        m_themeColor = theme->semanticColor(QStringLiteral("selection.border"));
        update();
    };
    connect(theme, &ThemeManager::themeChanged, this, refreshColor);
    refreshColor();
    initializeAnimation();
}

void SplitterHighlightItem::setHighlighted(bool highlighted) {
    if (m_highlighted == highlighted)
        return;
    m_highlighted = highlighted;
    animateHighlight();
    emit highlightedChanged();
}

void SplitterHighlightItem::geometryChange(const QRectF &next, const QRectF &previous) {
    QQuickItem::geometryChange(next, previous);
    if (next != previous)
        update();
}

void SplitterHighlightItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickItem::itemChange(change, data);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemTransformHasChanged)
        update();
}

QSGNode *SplitterHighlightItem::updatePaintNode(QSGNode *node, UpdatePaintNodeData *) {
    auto fill = m_color.isValid() ? m_color : m_themeColor;
    fill.setAlpha(qRound(fill.alpha() * m_progress));
    if (!window() || size().isEmpty() || fill.alpha() == 0) {
        delete node;
        return nullptr;
    }

    const auto dpr = window()->effectiveDevicePixelRatio();
    const auto origin = mapToScene(QPointF()) * dpr;
    const auto snapped = [origin, dpr](QPointF point) {
        return (QPointF((origin + point * dpr).toPoint()) - origin) / dpr;
    };
    auto *rectangle = node ? static_cast<QSGRectangleNode *>(node)
                           : window()->createRectangleNode();
    rectangle->setRect(QRectF(snapped(QPointF()), snapped(QPointF(width(), height()))));
    rectangle->setColor(fill);
    return rectangle;
}

void SplitterHighlightItem::afterSetAnimationEnabled(bool) {
    if (m_animation.state() == QAbstractAnimation::Running)
        animateHighlight();
}

void SplitterHighlightItem::afterSetTimeScale(double) {
    if (m_animation.state() == QAbstractAnimation::Running)
        animateHighlight();
}

void SplitterHighlightItem::animateHighlight() {
    const qreal target = m_highlighted ? 1 : 0;
    const int duration = getEffectiveAnimationTime(m_highlighted ? 100 : 300);
    const bool animated = duration > 0 && m_progress != target;
    AnimationUtils::configureSilently(m_animation, [&] {
        m_animation.stop();
        if (animated) {
            m_animation.setDuration(duration);
            m_animation.setStartValue(m_progress);
            m_animation.setEndValue(target);
        }
    });
    if (animated)
        m_animation.start();
    else
        setProgress(target);
}

void SplitterHighlightItem::setProgress(qreal progress) {
    if (m_progress == progress)
        return;
    m_progress = progress;
    update();
}
