#include "QuickInlineTextEdit.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QGuiApplication>
#include <QInputMethod>
#include <QMouseEvent>
#include <QQuickItem>
#include <QWindow>
#include <QStyleHints>
#include <QTouchEvent>

QuickInlineTextEdit::QuickInlineTextEdit(QQuickItem *host) : QObject(host), m_host(host) {
}

QuickInlineTextEdit::~QuickInlineTextEdit() {
    m_editing = false;
    m_touching = false;
    delete m_field.data();
}

bool QuickInlineTextEdit::ensureField() {
    if (m_field)
        return true;
    QQmlEngine *engine = nullptr;
    for (auto *item = m_host; item && !engine; item = item->parentItem())
        engine = qmlEngine(item);
    if (!engine)
        engine = &sharedEditorQmlEngine();
    installEditorQuickIcons(*engine);
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/InlineTextEdit.qml")));
    auto *object = component.createWithInitialProperties({{"controller", QVariant::fromValue(this)}});
    m_field = qobject_cast<QQuickItem *>(object);
    if (!m_field) {
        qWarning().noquote() << component.errorString();
        delete object;
        return false;
    }
    QQmlEngine::setObjectOwnership(m_field, QQmlEngine::CppOwnership);
    m_field->setParent(this);
    m_field->setParentItem(m_host);
    // Keep touch text selection inside the field even when its host is a pannable canvas.
    m_field->setAcceptTouchEvents(true);
    m_field->setKeepTouchGrab(true);
    m_field->installEventFilter(this);
    return true;
}

bool QuickInlineTextEdit::showAt(const QRectF &rect, const QString &text, const QFont &font,
                                 const Style &style, bool navigationEnabled) {
    if (!ensureField())
        return false;
    setGeometry(rect);
    m_editing = true;
    emit editingStarted(text, font, style, navigationEnabled);
    return true;
}

void QuickInlineTextEdit::setGeometry(const QRectF &rect) {
    if (m_field) {
        m_field->setPosition(rect.topLeft());
        m_field->setSize(rect.size());
    }
}

bool QuickInlineTextEdit::finish(bool commitInputMethod) {
    if (!m_editing)
        return false;
    m_editing = false;
    relayTouchCancel();
    if (m_field->hasActiveFocus()) {
        if (commitInputMethod)
            QGuiApplication::inputMethod()->commit();
        else
            QGuiApplication::inputMethod()->reset();
    }
    // An inactive window retains local focus. Leave it on the host so that
    // reactivation cannot give keyboard input to the hidden field.
    if (m_field->hasFocus()) {
        if (m_host->isFocusScope())
            m_field->setFocus(false);
        else
            m_host->setFocus(true);
    }
    m_field->setVisible(false);
    return true;
}

void QuickInlineTextEdit::submitActive(QWindow *window) {
    auto *field = window ? window->focusObject() : nullptr;
    if (auto *editor = qobject_cast<QuickInlineTextEdit *>(field ? field->parent() : nullptr))
        editor->submit();
}

void QuickInlineTextEdit::submit() {
    if (finish(true))
        emit textSubmitted(m_text);
}

void QuickInlineTextEdit::cancel() {
    if (finish(false))
        emit editCancelled();
}

void QuickInlineTextEdit::navigate(bool backwards) {
    if (finish(true))
        emit navigationRequested(m_text, backwards);
}

void QuickInlineTextEdit::updateInput(const QString &text) {
    if (m_text == text)
        return;
    m_text = text;
    emit textChanged(text);
}

bool QuickInlineTextEdit::contains(const QPointF &globalPosition) const {
    return m_editing && m_field->contains(m_field->mapFromGlobal(globalPosition));
}

void QuickInlineTextEdit::sendTouchMouse(QEvent::Type type, const QPointF &globalPosition,
                                         Qt::MouseButton button, Qt::MouseButtons buttons) {
    const auto local = m_field->mapFromGlobal(globalPosition);
    QMouseEvent event(type, local, m_field->mapToScene(local), globalPosition, button, buttons,
                      Qt::NoModifier);
    QCoreApplication::sendEvent(m_field, &event);
}

bool QuickInlineTextEdit::relayTouchBegin(const QPointF &globalPosition) {
    if (!contains(globalPosition))
        return false;
    relayTouchCancel();
    m_touching = true;
    m_touchStart = m_touchPosition = globalPosition;
    m_longPressDeadline.setRemainingTime(QGuiApplication::styleHints()->mousePressAndHoldInterval(),
                                         Qt::PreciseTimer);
    sendTouchMouse(QEvent::MouseButtonPress, globalPosition, Qt::LeftButton, Qt::LeftButton);
    return true;
}

void QuickInlineTextEdit::relayTouchMove(const QPointF &globalPosition) {
    if (!m_touching)
        return;
    m_touchPosition = globalPosition;
    if ((globalPosition - m_touchStart).manhattanLength() >=
        QGuiApplication::styleHints()->startDragDistance())
        m_longPressDeadline = QDeadlineTimer::Forever;
    sendTouchMouse(QEvent::MouseMove, globalPosition, Qt::NoButton, Qt::LeftButton);
}

void QuickInlineTextEdit::relayTouchEnd(const QPointF &globalPosition) {
    if (!m_touching)
        return;
    // Touch release can be delivered before an expired timer gets its turn in the event loop.
    const bool showMenu = m_longPressDeadline.hasExpired();
    m_touchPosition = globalPosition;
    relayTouchCancel();
    if (showMenu && m_editing) {
        emit contextMenuRequested(m_field->mapFromGlobal(globalPosition));
    }
}

void QuickInlineTextEdit::relayTouchCancel() {
    m_longPressDeadline = QDeadlineTimer::Forever;
    m_fieldTouchId = -1;
    if (m_touching) {
        m_touching = false;
        sendTouchMouse(QEvent::MouseButtonRelease, m_touchPosition, Qt::LeftButton, Qt::NoButton);
    }
}

bool QuickInlineTextEdit::handleFieldTouch(QTouchEvent *event) {
    if (event->deviceType() != QInputDevice::DeviceType::TouchScreen)
        return false;
    if (event->type() == QEvent::TouchBegin) {
        if (event->points().isEmpty())
            return false;
        const auto &point = event->points().first();
        if (!relayTouchBegin(point.globalPosition()))
            return false;
        m_fieldTouchId = point.id();
    } else if (m_fieldTouchId < 0) {
        return false;
    } else if (event->type() == QEvent::TouchCancel) {
        relayTouchCancel();
    } else if (const auto *point = event->pointById(m_fieldTouchId)) {
        if (point->state() == QEventPoint::State::Released)
            relayTouchEnd(point->globalPosition());
        else if (point->state() == QEventPoint::State::Updated)
            relayTouchMove(point->globalPosition());
    }
    event->accept();
    return true;
}

bool QuickInlineTextEdit::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_field && m_editing) {
        switch (event->type()) {
            case QEvent::TouchBegin:
            case QEvent::TouchUpdate:
            case QEvent::TouchEnd:
            case QEvent::TouchCancel:
                return handleFieldTouch(static_cast<QTouchEvent *>(event));
            default:
                break;
        }
    }
    return QObject::eventFilter(watched, event);
}
