#include "TransportPopupWindow.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/Support/ObjectContext.h>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>
#include <QTimer>
#include <algorithm>

TransportPopupWindow::TransportPopupWindow(QObject *owner)
    : m_owner(owner) {
    QObject::setParent(owner);
    ObjectContext::bind(this);
    if (owner)
        owner->installEventFilter(this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TransportPopupWindow::appearanceChanged);
    connect(this, &TransportPopupWindow::languageChanged, engine(), &QQmlEngine::retranslate);
}

QFont TransportPopupWindow::controlFont() const {
    return QGuiApplication::font();
}

void TransportPopupWindow::setPresentationAnchor(QQuickItem *anchor) {
    if (m_presentationAnchor == anchor)
        return;
    if (isVisible())
        hide();
    m_presentationAnchor = anchor;
}

void TransportPopupWindow::restoreOwnerFocus() {
    const QPointer<QWindow> owner = transientParent();
    QTimer::singleShot(0, this, [this, owner] {
        const auto *focus = QGuiApplication::focusWindow();
        if (!isVisible() && owner && owner == transientParent() && owner->isVisible() &&
            !QGuiApplication::modalWindow() && (!focus || focus == owner || !focus->isVisible()))
            owner->requestActivate();
    });
}

bool TransportPopupWindow::eventFilter(QObject *object, QEvent *event) {
    if (EditorPopupWindow::eventFilter(object, event))
        return true;
    const auto type = event->type();
    if (object == m_owner) {
        if (type == QEvent::FontChange || type == QEvent::PaletteChange)
            emit appearanceChanged();
        else if (type == QEvent::LanguageChange || type == QEvent::LocaleChange)
            emit languageChanged();
    }
    // Consume only the press that dismisses this popup, whichever window received it.
    if ((type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) &&
        isVisible() && m_presentationAnchor && (object == this || object == transientParent())) {
        const auto global = static_cast<QMouseEvent *>(event)->globalPosition();
        if (!geometry().contains(global.toPoint()) &&
            m_presentationAnchor->contains(m_presentationAnchor->mapFromGlobal(global))) {
            cancelEditing();
            event->accept();
            return true;
        }
    }
    return false;
}

void TransportPopupWindow::showFormAt(const QPoint &globalPos, const QUrl &source,
                                      const QVariantMap &properties) {
    if (!rootObject()) {
        auto initial = properties;
        initial.insert("transport", QVariant::fromValue(this));
        setInitialProperties(initial);
        setSource(source);
        if (auto *root = rootObject()) {
            const auto grow = [this] {
                if (isVisible())
                    fitFormAtAnchor(size());
            };
            connect(root, &QQuickItem::implicitWidthChanged, this, grow, Qt::QueuedConnection);
            connect(root, &QQuickItem::implicitHeightChanged, this, grow, Qt::QueuedConnection);
        }
    }
    if (!rootObject())
        return;
    auto *host = quickItemWindow(m_presentationAnchor);
    if (!host)
        host = qobject_cast<QWindow *>(m_owner);
    setTransientParent(host);
    m_formAnchor = globalPos;
    if (auto *display = QGuiApplication::screenAt(globalPos))
        setScreen(display);
    fitFormAtAnchor();
    show();
    raise();
}

void TransportPopupWindow::fitFormAtAnchor(const QSize &minimum) {
    const auto *root = rootObject();
    auto popupSize = QSize(qCeil(root->implicitWidth()), qCeil(root->implicitHeight()))
                         .expandedTo(minimum);
    auto position = m_formAnchor;
    if (const auto *display = screen()) {
        const auto bounds = display->availableGeometry();
        popupSize = popupSize.boundedTo(bounds.size());
        if (QRect(position, popupSize).right() > bounds.right())
            position.setX(bounds.right() - popupSize.width());
        if (QRect(position, popupSize).bottom() > bounds.bottom())
            position.setY(position.y() - popupSize.height());
        position.setX(std::max(position.x(), bounds.left()));
        position.setY(std::max(position.y(), bounds.top()));
    }
    const QRect bounds(position, popupSize);
    if (bounds != geometry())
        setGeometry(bounds);
}

void TransportPopupWindow::mousePressEvent(QMouseEvent *event) {
    if (!QRectF(QPointF(), size()).contains(event->position())) {
        hide();
        event->accept();
        return;
    }
    QQuickView::mousePressEvent(event);
}

void TransportPopupWindow::cancelEditing() {
    hide();
    restoreOwnerFocus();
}

void TransportPopupWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && rootObject()) {
        emit escapePressed();
        event->accept();
        return;
    }
    QQuickView::keyPressEvent(event);
}
