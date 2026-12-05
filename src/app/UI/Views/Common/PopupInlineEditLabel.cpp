#include "PopupInlineEditLabel.h"
#include "QuickInlineTextEdit.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "TransportPopupWindow.h"
#include <lite/Support/ObjectContext.h>
#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QStyleHints>
#include <QWindow>
#include <QtMath>
#include <utility>

PopupInlineEditLabel::PopupInlineEditLabel(QObject *owner)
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

void PopupInlineEditLabel::setPopupWindow(TransportPopupWindow *popup) {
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
        m_clickTimer.start(QGuiApplication::styleHints()->mouseDoubleClickInterval());
    }
}

void PopupInlineEditLabel::openPopup() {
    if (std::exchange(m_ignoreNextOpen, false) || !m_anchor || popupOpen())
        return;
    const SingletonRegistry::Scope scope(m_context);
    m_popup->setPresentationAnchor(m_anchor);
    emit popupAboutToShow();
    preparePopup();
    presentPopup(m_anchor->mapToGlobal(QPointF(0, m_anchor->height())).toPoint());
}

bool PopupInlineEditLabel::editing() const {
    return m_editor && m_editor->isEditing();
}

void PopupInlineEditLabel::beginEditing(QQuickItem *anchor, const QFont &font, const QString &name,
                                        bool leading, bool trailing) {
    if (!anchor || editing())
        return;
    m_anchor = anchor;
    m_clickTimer.stop();
    m_ignoreNextOpen = false;
    if (popupOpen()) {
        const QScopedValueRollback closing(m_closingFromAnchor, true);
        m_popup->close();
    }
    if (!m_editor) {
        m_editor = new QuickInlineTextEdit(anchor);
        connect(m_editor, &QuickInlineTextEdit::textSubmitted, this,
                [this](const QString &draft) { endEditing(draft, true); });
        connect(m_editor, &QuickInlineTextEdit::editCancelled, this,
                [this] { endEditing({}, false); });
        const auto resize = [this, anchor] {
            if (editing())
                m_editor->setGeometry(anchor->boundingRect());
        };
        connect(anchor, &QQuickItem::widthChanged, this, resize);
        connect(anchor, &QQuickItem::heightChanged, this, resize);
    }
    const auto palette = TransportPopupWindow::colors();
    const auto color = [&](const QString &name) { return palette.value(name).value<QColor>(); };
    QuickInlineTextEdit::Style style;
    style.foreground = color(QStringLiteral("text.primary"));
    style.background = color(QStringLiteral("surface.input"));
    style.underline = color(QStringLiteral("control.border.focus"));
    style.selection = color(QStringLiteral("selection.textFill"));
    style.selectedText = color(QStringLiteral("selection.text"));
    // Leave two inner pixels per side and space for the caret in the inline editor.
    const int editWidth = qRound(QFontMetricsF(font).horizontalAdvance(m_text)) + 5;
    style.horizontalPadding = qBound(0, qFloor((anchor->width() - editWidth) / 2), 12);
    style.radius = leading ? 4 : 0;
    style.rightRadius = trailing ? 4 : 0;
    style.horizontalAlignment = Qt::AlignHCenter;
    style.accessibleName = name;
    m_initialText = m_text;
    if (!m_editor->showAt(anchor->boundingRect(), m_text, font, style))
        return;
    emit editingChanged();
    qApp->installEventFilter(this);
    const SingletonRegistry::Scope scope(m_context);
    emit editingStarted();
}

void PopupInlineEditLabel::endEditing(const QString &draft, bool submit) {
    qApp->removeEventFilter(this);
    emit editingChanged();
    if (submit && draft != m_initialText) {
        const SingletonRegistry::Scope scope(m_context);
        submitText(draft);
    }
}

bool PopupInlineEditLabel::eventFilter(QObject *object, QEvent *event) {
    if (object == m_popup && event->type() == QEvent::Hide && m_anchor) {
        const bool pressedAnchor = QGuiApplication::mouseButtons().testFlag(Qt::LeftButton) &&
                                   m_anchor->contains(m_anchor->mapFromGlobal(QCursor::pos()));
        if (pressedAnchor && !m_closingFromAnchor)
            m_ignoreNextOpen = true;
        if (pressedAnchor || m_closingFromAnchor)
            m_popup->restoreOwnerFocus();
    }
    const auto type = event->type();
    if (editing() && (type == QEvent::MouseButtonPress || type == QEvent::Wheel ||
                      type == QEvent::Hide) && !m_editor->menuVisible()) {
        auto *owner = quickRenderWindow(m_anchor);
        if (type == QEvent::MouseButtonPress) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const auto *surface = qobject_cast<QWindow *>(object);
            if ((surface && surface != owner && surface != m_anchor->window()) ||
                !m_editor->contains(mouse->globalPosition()))
                m_editor->submit();
        } else if (type == QEvent::Wheel || object == m_owner || object == owner) {
            m_editor->submit();
        }
    }
    return QObject::eventFilter(object, event);
}
