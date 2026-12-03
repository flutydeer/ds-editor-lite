#include "PopupInlineEditLabel.h"
#include <lite/Support/ObjectContext.h>
#include <QApplication>
#include <QCursor>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QWidget>
#include <QWindow>
#include <utility>

PopupInlineEditLabel::PopupInlineEditLabel(QWidget *owner)
    : QObject(owner), m_owner(owner), m_context(SingletonRegistry::current()) {
    ObjectContext::bind(this);
    m_clickTimer.setSingleShot(true);
    connect(&m_clickTimer, &QTimer::timeout, this, &PopupInlineEditLabel::openPopup);
}

void PopupInlineEditLabel::setText(const QString &text) {
    if (m_text != text) {
        m_text = text;
        emit textChanged();
    }
}

void PopupInlineEditLabel::setPopupWindow(QWindow *popup) {
    m_popup = popup;
    popup->QObject::setParent(this);
    popup->installEventFilter(this);
}

bool PopupInlineEditLabel::popupOpen() const {
    return m_popup && m_popup->isVisible();
}

void PopupInlineEditLabel::press(QQuickItem *anchor, bool immediate) {
    if (!anchor || !m_popup)
        return;
    m_clickTimer.stop();
    m_anchor = anchor;
    if (popupOpen()) {
        const QScopedValueRollback closing(m_closingFromAnchor, true);
        m_popup->close();
    } else if (immediate) {
        openPopup();
    } else {
        m_clickTimer.start(QApplication::doubleClickInterval());
    }
}

void PopupInlineEditLabel::openPopup() {
    if (std::exchange(m_ignoreNextOpen, false) || !m_anchor || popupOpen())
        return;
    const SingletonRegistry::Scope scope(m_context);
    emit popupAboutToShow();
    preparePopup();
    presentPopup(m_anchor->mapToGlobal(QPointF(0, m_anchor->height())).toPoint());
}

void PopupInlineEditLabel::beginEditing(QQuickItem *anchor) {
    m_clickTimer.stop();
    m_ignoreNextOpen = false;
    if (popupOpen()) {
        const QScopedValueRollback closing(m_closingFromAnchor, true);
        m_popup->close();
    }
    m_editAnchor = anchor;
    m_initialText = m_text;
    qApp->installEventFilter(this);
    const SingletonRegistry::Scope scope(m_context);
    emit editingStarted();
}

void PopupInlineEditLabel::endEditing(const QString &draft, bool submit) {
    qApp->removeEventFilter(this);
    m_editAnchor.clear();
    if (submit && draft != m_initialText) {
        const SingletonRegistry::Scope scope(m_context);
        submitText(draft);
    }
}

bool PopupInlineEditLabel::eventFilter(QObject *object, QEvent *event) {
    if (object == m_popup && (event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
        if (event->type() == QEvent::Hide && !m_closingFromAnchor && m_anchor &&
            QGuiApplication::mouseButtons().testFlag(Qt::LeftButton) &&
            m_anchor->contains(m_anchor->mapFromGlobal(QCursor::pos())))
            m_ignoreNextOpen = true;
        emit popupOpenChanged();
    }
    if (m_editAnchor) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (!m_editAnchor->contains(m_editAnchor->mapFromGlobal(mouse->globalPosition())))
                emit finishRequested();
        } else if (event->type() == QEvent::Wheel ||
                   (event->type() == QEvent::Hide && object == m_owner)) {
            emit finishRequested();
        }
    }
    return QObject::eventFilter(object, event);
}
