#include <QApplication>
#include <QAbstractButton>
#include <QEvent>
#include <QMouseEvent>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Controls/ToolTipFilter.h>

ToolTipFilter::ToolTipFilter(QObject *parent, const int showDelay, const bool followCursor,
                             const bool animation)
    : QObject(parent) {
    m_widget = qobject_cast<QWidget *>(parent);
    if (m_widget)
        m_widget->setAttribute(Qt::WA_Hover, true);
    m_showDelay = showDelay;
    m_followCursor = followCursor;
    m_animationEnabled = animation;

    if (const auto button = dynamic_cast<QAbstractButton *>(parent)) {
        const auto shortcut = button->shortcut();
        if (!shortcut.isEmpty())
            m_shortcutKey = shortcut.toString();
    }

    m_timer.setInterval(m_showDelay);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [&] {
        if (mouseInParent) {
            showToolTip();
        }
    });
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
        return false;
    }
    if (type == QEvent::ToolTip)
        return true;
    if (type == QEvent::Hide || type == QEvent::Leave) {
        setHovered(false);
    } else if (type == QEvent::Enter) {
        setHovered(true);
    } else if (type == QEvent::MouseButtonPress) {
        hideToolTip();
    } else if (type == QEvent::HoverMove) {
        if (m_followCursor && m_tooltip)
            m_tooltip->moveTo(QCursor::pos());
    }

    return QObject::eventFilter(object, event);
}

void ToolTipFilter::setHovered(bool hovered, QQuickItem *source) {
    QWindow *window = nullptr;
    if (hovered && source && source->window()) {
        window = QQuickRenderControl::renderWindowFor(source->window());
        if (!window)
            window = source->window();
    }
    if (m_hoverWindow != window) {
        if (m_hoverWindow)
            m_hoverWindow->removeEventFilter(this);
        m_hoverWindow = window;
        if (window)
            window->installEventFilter(this);
    }
    m_hoverItem = source;
    mouseInParent = hovered;
    if (hovered) {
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
    if (m_hoverWindow && (!m_hoverItem || !m_hoverItem->isVisible()))
        return;
    if (!m_tooltip) {
        auto *tip = new ToolTip(title(), parent());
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
    m_tooltip->setTitle(title());
    m_tooltip->showAt(QCursor::pos(), m_hoverWindow);
}

void ToolTipFilter::hideToolTip() {
    if (m_tooltip)
        m_tooltip->hideWithAnimation();
}

int ToolTipFilter::showDelay() const {
    return m_showDelay;
}

void ToolTipFilter::setShowDelay(const int delay) {
    m_showDelay = delay;
    m_timer.setInterval(m_showDelay);
}

bool ToolTipFilter::followCursor() const {
    return m_followCursor;
}

void ToolTipFilter::setFollowCursor(const bool on) {
    m_followCursor = on;
}

bool ToolTipFilter::animation() const {
    return m_animationEnabled;
}

void ToolTipFilter::setAnimation(const bool on) {
    m_animationEnabled = on;
    if (m_tooltip)
        m_tooltip->setAnimationEnabled(on);
}

QString ToolTipFilter::title() const {
    return m_widget ? m_widget->toolTip() : m_title;
}

void ToolTipFilter::setTitle(const QString &text) {
    if (m_widget)
        m_widget->setToolTip(text);
    else
        m_title = text;
    if (m_tooltip)
        m_tooltip->setTitle(text);
}

QString ToolTipFilter::shortcutKey() const {
    return m_shortcutKey;
}

void ToolTipFilter::setShortcutKey(const QString &text) {
    m_shortcutKey = text;
    if (m_tooltip)
        m_tooltip->setShortcutKey(text);
}

QList<QString> ToolTipFilter::message() const {
    return m_message;
}

void ToolTipFilter::setMessage(const QList<QString> &text) {
    m_message = text;
    if (m_tooltip)
        m_tooltip->setMessage(text);
}

void ToolTipFilter::appendMessage(const QString &text) {
    m_message.append(text);
    if (m_tooltip)
        m_tooltip->appendMessage(text);
}

void ToolTipFilter::clearMessage() {
    m_message.clear();
    if (m_tooltip)
        m_tooltip->clearMessage();
}
