#include "ViewportScrollInput.h"
#include "UI/Views/Common/EditorScrollBars.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QStyleHints>
#include <QWheelEvent>
#include <qqml.h>
#include <algorithm>

static void registerViewportScrollInput() {
    qmlRegisterType<ViewportScrollInput>("DsEditor.Controls", 1, 0, "ViewportScrollInput");
}
Q_COREAPP_STARTUP_FUNCTION(registerViewportScrollInput)

void ViewportScrollInput::bindViewport(QQuickItem *viewport, bool horizontalOnly) {
    m_horizontalOnly = horizontalOnly;
    m_viewport = viewport;
    viewport->installEventFilter(this);
    installAxis(Qt::Horizontal);
    if (horizontalOnly)
        return;
    installAxis(Qt::Vertical);
    auto *bars = new EditorScrollBars(*this);
    bars->verticalBar()->setRevealOnRangeChange(false);
    bars->verticalBar()->installEventFilter(this);
    connect(bars->verticalBar(), &EditorScrollBar::interactionStarted, this,
            &ViewportScrollInput::stop);
    const auto refresh = [this, bars] {
        bars->setMetrics({width(), m_contentSize.height()}, {0, m_offset.y()}, {0, m_rowHeight});
    };
    connect(this, &ViewportScrollInput::metricsChanged, this, refresh);
    connect(this, &QQuickItem::widthChanged, this, refresh);
    connect(bars, &EditorScrollBars::offsetChangeRequested, this,
            [this](QPointF offset) { emit verticalScrollRequested(offset.y()); });
    refresh();
}

void ViewportScrollInput::installAxis(Qt::Orientation axis) {
    const bool horizontal = axis == Qt::Horizontal;
    const auto extent = [this, horizontal] { return horizontal ? width() : height(); };
    const auto maximum = [this, horizontal, extent] {
        const auto size = horizontal ? m_contentSize.width() : m_contentSize.height();
        return std::max(0., size - extent());
    };
    const auto bounded = [this, maximum](double value) {
        return std::clamp(m_horizontalOnly ? value : double(qRound(value)), 0., maximum());
    };
    m_wheel.setScrollTarget(axis, {
        .value = [this, horizontal] { return horizontal ? m_offset.x() : m_offset.y(); },
        .setValue = [this, horizontal, bounded](double value) {
            if (!m_viewport)
                return;
            if (horizontal)
                emit horizontalScrollRequested(bounded(value));
            else
                emit verticalScrollRequested(bounded(value));
        },
        .boundedValue = bounded,
        .step = [this, horizontal, extent] {
            if (!horizontal && m_rowHeight > 0) {
                const int lines = QGuiApplication::styleHints()->wheelScrollLines();
                if (lines > 0)
                    return m_rowHeight * lines;
            }
            return extent() * 0.15;
        },
        .canScroll = [maximum] { return maximum() > 0.; },
    });
}

bool ViewportScrollInput::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() != QEvent::Wheel || !m_viewport || !m_viewport->isVisible() ||
        !m_viewport->isEnabled())
        return QQuickItem::eventFilter(watched, event);
    auto *wheel = static_cast<QWheelEvent *>(event);
    if (watched == m_viewport && WheelInput::isDirectScroll(wheel))
        return false;
    if (wheel->modifiers() != Qt::NoModifier)
        return false;
    emit wheelStarted();
    if (m_horizontalOnly)
        return m_wheel.handleWheel(wheel, WheelInputController::Action::HorizontalScroll,
                                   WheelInput::dominantAxis(wheel));
    return m_wheel.handleWheel(wheel);
}
