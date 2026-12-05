#include <QCursor>
#include <QEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickWindow>

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Controls/ToolTipFilter.h>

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
                setHovered(false);
        } else if (type == QEvent::Hide || type == QEvent::WindowDeactivate) {
            setHovered(false);
        }
    }

    return QObject::eventFilter(object, event);
}

void ToolTipFilter::setHovered(bool hovered, QQuickItem *source) {
    QWindow *window = hovered && source ? source->window() : nullptr;
    if (m_hoverWindow != window) {
        if (m_hoverWindow)
            m_hoverWindow->removeEventFilter(this);
        m_hoverWindow = window;
        if (window)
            window->installEventFilter(this);
    }
    m_hoverItem = window ? source : nullptr;
    if (window) {
        m_timer.start();
    } else {
        m_timer.stop();
        hideToolTip();
    }
}

ToolTipFilter::~ToolTipFilter() {
    delete m_tooltip;
}

void ToolTipFilter::showToolTip() {
    if (!m_hoverWindow || !m_hoverItem || m_hoverItem->window() != m_hoverWindow.data() ||
        !m_hoverItem->isVisible())
        return;
    if (!m_tooltip) {
        auto *tip = new ToolTip(m_title, parent());
        m_tooltip = tip;
        tip->setAnimationEnabled(m_animationEnabled);
        if (!m_shortcutKey.isEmpty())
            tip->setShortcutKey(m_shortcutKey);
        tip->setMessage(m_message);
        connect(tip, &ToolTip::hideAnimationFinished, this, [this, tip] {
            if (m_tooltip == tip)
                m_tooltip.clear();
            tip->deleteLater();
        });
    }
    m_tooltip->setTitle(m_title);
    m_tooltip->showAt(QCursor::pos(), m_hoverWindow);
}

void ToolTipFilter::hideToolTip() {
    if (m_tooltip)
        m_tooltip->hideWithAnimation();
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
