#include "OptionPageScrollBars.h"
#include "UI/Views/Common/EditorScrollBars.h"

#include <QCoreApplication>
#include <QWheelEvent>
#include <qqml.h>
#include <algorithm>

static void registerOptionPageScrollBars() {
    qmlRegisterType<OptionPageScrollBars>("DsEditor.Options", 1, 0, "OptionPageScrollBars");
}
Q_COREAPP_STARTUP_FUNCTION(registerOptionPageScrollBars)

OptionPageScrollBars::OptionPageScrollBars(QQuickItem *parent) : QQuickItem(parent) {
    auto *bars = new EditorScrollBars(*this);
    bars->verticalBar()->setRevealOnRangeChange(false);
    bars->verticalBar()->installEventFilter(this);
    connect(bars->verticalBar(), &EditorScrollBar::interactionStarted, this,
            &OptionPageScrollBars::stopWheelMotion);
    const auto refresh = [this, bars] {
        bars->setMetrics({width(), m_contentHeight}, {0, m_contentY});
    };
    connect(this, &OptionPageScrollBars::metricsChanged, this, refresh);
    connect(this, &QQuickItem::widthChanged, this, refresh);
    connect(bars, &EditorScrollBars::offsetChangeRequested, this,
            [this](QPointF offset) { emit scrollRequested(offset.y()); });

    const auto installWheelTarget = [this](Qt::Orientation axis, const char *extent,
                                           const char *offset) {
        const auto viewportExtent = [this, axis] {
            if (!m_viewport)
                return 0.;
            return axis == Qt::Horizontal ? m_viewport->width() : m_viewport->height();
        };
        const auto maximum = [this, extent, viewportExtent] {
            return m_viewport
                       ? std::max(0., m_viewport->property(extent).toReal() - viewportExtent())
                       : 0.;
        };
        const auto boundedValue = [maximum](double value) {
            return std::clamp(double(qRound(value)), 0., maximum());
        };
        m_wheel.setScrollTarget(
            axis, {
                      .value =
                          [this, offset] {
                              return m_viewport ? m_viewport->property(offset).toReal() : 0.;
                          },
                      .setValue =
                          [this, offset, boundedValue](double value) {
                              if (m_viewport)
                                  m_viewport->setProperty(offset, boundedValue(value));
                          },
                      .boundedValue = boundedValue,
                      .step = [viewportExtent] { return viewportExtent() * 0.15; },
                      .canScroll = [maximum] { return maximum() > 0.; },
                  });
    };
    installWheelTarget(Qt::Horizontal, "contentWidth", "contentX");
    installWheelTarget(Qt::Vertical, "contentHeight", "contentY");
}

void OptionPageScrollBars::setViewport(QQuickItem *viewport) {
    if (m_viewport == viewport)
        return;
    m_wheel.stop();
    if (m_viewport)
        m_viewport->removeEventFilter(this);
    m_viewport = viewport;
    if (m_viewport)
        m_viewport->installEventFilter(this);
    emit viewportChanged();
}

bool OptionPageScrollBars::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::Wheel || !m_viewport || !m_viewport->isVisible() ||
        !m_viewport->isEnabled()) {
        return QQuickItem::eventFilter(watched, event);
    }
    auto *wheel = static_cast<QWheelEvent *>(event);
    if (wheel->modifiers() != Qt::NoModifier)
        return false;
    if (m_viewport->property("flicking").toBool())
        QMetaObject::invokeMethod(m_viewport, "cancelFlick");
    return m_wheel.handleWheel(wheel);
}
