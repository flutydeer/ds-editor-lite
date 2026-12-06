#include <QCursor>
#include <QEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <utility>

ToolTipFilter::ToolTipFilter(QObject *parent, const int showDelay, const bool animation)
    : QObject(parent), m_animationEnabled(animation) {
    m_timer.setInterval(showDelay);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ToolTipFilter::showToolTip);
}

bool ToolTipFilter::eventFilter(QObject *object, QEvent *event) {
    const auto type = event->type();
    if (object == m_hoverWindow && m_hoverWindow) {
        // A native tooltip can change which surface receives the item's hover leave.
        if (type == QEvent::MouseMove || type == QEvent::Enter || type == QEvent::Leave) {
            const QPointF global = type == QEvent::MouseMove
                                       ? static_cast<QMouseEvent *>(event)->globalPosition()
                                       : QPointF(QCursor::pos());
            if (!m_hoverItem || !m_hoverItem->contains(m_hoverItem->mapFromGlobal(global)))
                cancelHover();
        } else if (type == QEvent::Hide || type == QEvent::WindowDeactivate) {
            cancelHover();
        }
    }

    return QObject::eventFilter(object, event);
}

void ToolTipFilter::setHovered(bool hovered, QQuickItem *source) {
    if (!hovered) {
        // Showing a native tooltip can generate a leave while the cursor is still over its owner.
        if (source && source == m_hoverItem && source->isVisible() && source->isEnabled() &&
            source->window() == m_hoverWindow &&
            source->contains(source->mapFromGlobal(QCursor::pos())))
            return;
        cancelHover(source);
        return;
    }
    if (!source || !source->window() || (source == m_hoverItem && source->window() == m_hoverWindow))
        return;
    cancelHover();
    m_hoverWindow = source->window();
    m_hoverItem = source;
    m_hoverWindow->installEventFilter(this);
    m_timer.start();
}

void ToolTipFilter::cancelHover(QQuickItem *source) {
    // Quick can enter the next control before delivering the previous control's leave.
    if (source && source != m_hoverItem)
        return;
    m_timer.stop();
    if (m_hoverWindow)
        m_hoverWindow->removeEventFilter(this);
    m_hoverWindow.clear();
    m_hoverItem.clear();
    if (const auto outgoing = std::exchange(m_tooltip, {}))
        outgoing->hideWithAnimation();
}

void ToolTipFilter::updateHint(const QString &title, QQuickItem *source) {
    setHovered(!title.isEmpty(), source);
    if (source && source == m_hoverItem && !title.isEmpty())
        setTitle(title);
}

ToolTipFilter::~ToolTipFilter() {
    delete m_tooltip;
}

void ToolTipFilter::showToolTip() {
    if (!m_hoverWindow || !m_hoverItem || m_hoverItem->window() != m_hoverWindow.data() ||
        !m_hoverItem->isVisible() || !m_hoverItem->isEnabled())
        return;
    if (!m_tooltip) {
        auto *tip = new ToolTip(m_title, m_hoverItem);
        m_tooltip = tip;
        tip->setAnimationEnabled(m_animationEnabled);
        if (!m_shortcutKey.isEmpty())
            tip->setShortcutKey(m_shortcutKey);
        tip->setMessage(m_message);
        connect(tip, &ToolTip::hideAnimationFinished, this, [this, tip] {
            if (m_tooltip == tip)
                m_tooltip.clear();
        });
        connect(tip, &ToolTip::hideAnimationFinished, tip, &QObject::deleteLater);
    }
    m_tooltip->setTitle(m_title);
    m_tooltip->showAt(QCursor::pos(), m_hoverWindow);
}

void ToolTipFilter::setTitle(const QString &text) {
    m_title = text;
    if (m_tooltip)
        m_tooltip->setTitle(text);
}

void ToolTipFilter::setShortcutKey(const QString &text) {
    m_shortcutKey = text;
    if (m_tooltip)
        m_tooltip->setShortcutKey(text);
}

void ToolTipFilter::setMessage(const QStringList &text) {
    m_message = text;
    if (m_tooltip)
        m_tooltip->setMessage(text);
}
