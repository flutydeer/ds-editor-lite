#include "OptionPageScrollBars.h"
#include "UI/Views/Common/EditorScrollBars.h"

#include <QCoreApplication>
#include <qqml.h>

static void registerOptionPageScrollBars() {
    qmlRegisterType<OptionPageScrollBars>("DsEditor.Options", 1, 0, "OptionPageScrollBars");
}
Q_COREAPP_STARTUP_FUNCTION(registerOptionPageScrollBars)

OptionPageScrollBars::OptionPageScrollBars(QQuickItem *parent) : QQuickItem(parent) {
    auto *bars = new EditorScrollBars(*this);
    bars->verticalBar()->setRevealOnRangeChange(false);
    const auto refresh = [this, bars] {
        bars->setMetrics({width(), m_contentHeight}, {0, m_contentY});
    };
    connect(this, &OptionPageScrollBars::metricsChanged, this, refresh);
    connect(this, &QQuickItem::widthChanged, this, refresh);
    connect(bars, &EditorScrollBars::offsetChangeRequested, this,
            [this](QPointF offset) { emit scrollRequested(offset.y()); });
}
