#include "QuickInlineTextEdit.h"
#include "QuickInlineTextVisual.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>

#include <QQmlComponent>
#include <QQmlEngine>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QInputMethod>
#include <QMouseEvent>
#include <QQuickItem>
#include <QWindow>
#include <QStyleHints>
#include <QQmlProperty>
#include <QPalette>
#include <QTimer>
#include <QTouchEvent>

QuickInlineTextEdit::QuickInlineTextEdit(QQuickItem *host) : QObject(host), m_host(host) {
}

QuickInlineTextEdit::~QuickInlineTextEdit() {
    m_editing = false;
    m_touching = false;
    delete m_visual;
    delete m_field.data();
}

bool QuickInlineTextEdit::ensureField() {
    if (m_field)
        return true;
    QQmlEngine *engine = nullptr;
    for (auto *item = m_host; item && !engine; item = item->parentItem())
        engine = qmlEngine(item);
    if (!engine) {
        // C++ scenes share the Controls component cache while any editor uses it.
        static std::weak_ptr<QQmlEngine> shared;
        m_ownedEngine = shared.lock();
        if (!m_ownedEngine) {
            m_ownedEngine = std::make_shared<QQmlEngine>();
            shared = m_ownedEngine;
        }
        engine = m_ownedEngine.get();
    }
    installEditorQuickIcons(*engine);
    QQmlComponent component(engine, QUrl(QStringLiteral("qrc:/ui/InlineTextEdit.qml")));
    auto *object = component.create();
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
    m_visual = new QuickInlineTextVisual(m_host, m_field);
    m_visual->setParent(this);
    m_field->installEventFilter(this);
    connect(m_field, SIGNAL(accepted()), this, SLOT(submit()));
    connect(m_field, SIGNAL(cancelRequested()), this, SLOT(cancel()));
    connect(m_field, SIGNAL(navigateRequested(bool)), this, SLOT(navigate(bool)));
    connect(m_field, SIGNAL(editedText(QString)), this, SIGNAL(textChanged(QString)));
    connect(m_field, SIGNAL(menuVisibleChanged()), this, SLOT(menuVisibilityChanged()));
    return true;
}

bool QuickInlineTextEdit::showAt(const QRectF &rect, const QString &text, const QFont &font,
                                 const Style &style, bool navigationEnabled) {
    if (!ensureField())
        return false;
    ++m_session;
    setGeometry(rect);
    m_field->setProperty("font", font);
    if (style.horizontalAlignment)
        m_field->setProperty("horizontalAlignment", int(style.horizontalAlignment));
    else
        QQmlProperty(m_field, QStringLiteral("horizontalAlignment")).reset();
    m_field->setProperty("fieldName", style.accessibleName);
    const auto palette = QGuiApplication::palette();
    auto colors = style;
    if (!colors.selection.isValid())
        colors.selection = palette.highlight().color();
    if (!colors.selectedText.isValid())
        colors.selectedText = palette.highlightedText().color();
    m_visual->configure(font, colors);
    m_field->setProperty("fieldPadding", style.horizontalPadding + 2 + int(style.fullBorder));
    m_field->setProperty("fullBorder", style.fullBorder);
    m_field->setProperty("navigationEnabled", navigationEnabled);
    m_field->setProperty("text", text);
    m_editing = true;
    m_field->setVisible(true);
    m_visual->setVisible(true);
    m_field->forceActiveFocus(Qt::OtherFocusReason);
    QMetaObject::invokeMethod(m_field, "selectAll");
    return true;
}

void QuickInlineTextEdit::setGeometry(const QRectF &rect) {
    if (m_field) {
        m_field->setPosition(rect.topLeft());
        m_field->setSize(rect.size());
        m_visual->setPosition(rect.topLeft());
        m_visual->setSize(rect.size());
    }
}

bool QuickInlineTextEdit::finish(bool commitInputMethod) {
    if (!m_editing)
        return false;
    m_editing = false;
    m_menuOwnsFocus = false;
    relayTouchCancel();
    if (m_field->hasActiveFocus()) {
        if (commitInputMethod)
            QGuiApplication::inputMethod()->commit();
        else
            QGuiApplication::inputMethod()->reset();
        m_host->forceActiveFocus(Qt::OtherFocusReason);
    }
    m_field->setVisible(false);
    m_visual->setVisible(false);
    return true;
}

void QuickInlineTextEdit::submit() {
    if (finish(true))
        emit textSubmitted(m_field->property("text").toString());
}

void QuickInlineTextEdit::cancel() {
    if (finish(false))
        emit editCancelled();
}

void QuickInlineTextEdit::navigate(bool backwards) {
    if (finish(true))
        emit navigationRequested(m_field->property("text").toString(), backwards);
}

void QuickInlineTextEdit::menuVisibilityChanged() {
    if (!m_editing)
        return;
    if (m_field->property("menuVisible").toBool()) {
        m_menuOwnsFocus = true;
        return;
    }
    if (!m_menuOwnsFocus)
        return;
    QTimer::singleShot(0, this, [this, session = m_session] {
        if (m_session != session || !m_editing || m_field->property("menuVisible").toBool())
            return;
        auto *owner = quickItemWindow(m_field);
        auto *active = QGuiApplication::focusWindow();
        if (owner && (!active || active == owner || active->transientParent() == owner)) {
            // A popup's asynchronous activation can still be queued after its close event.
            if (QGuiApplication::applicationState() == Qt::ApplicationActive)
                owner->requestActivate();
            m_field->forceActiveFocus(Qt::PopupFocusReason);
        }
        m_menuOwnsFocus = false;
    });
}

bool QuickInlineTextEdit::menuVisible() const {
    return isEditing() && (m_menuOwnsFocus || m_field->property("menuVisible").toBool());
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
        const auto local = QVariant::fromValue(m_field->mapFromGlobal(globalPosition));
        QMetaObject::invokeMethod(m_field, "popupAt", Q_ARG(QVariant, local));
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
            case QEvent::InputMethod:
                m_visual->setComposition(*static_cast<QInputMethodEvent *>(event));
                break;
            case QEvent::FocusOut: {
                const auto reason = static_cast<QFocusEvent *>(event)->reason();
                if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason) {
                    QTimer::singleShot(0, this, [this, session = m_session] {
                        if (session == m_session && m_editing && !m_menuOwnsFocus &&
                            !m_field->hasActiveFocus() &&
                            !m_field->property("menuVisible").toBool())
                            submit();
                    });
                }
                break;
            }
            default:
                break;
        }
    }
    return QObject::eventFilter(watched, event);
}
