#include "PopupInlineEditLabel.h"
#include "QuickInlineTextEdit.h"
#include "TransportPopupWindow.h"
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

bool PopupInlineEditLabel::editing() const {
    return m_editor && m_editor->isEditing();
}

void PopupInlineEditLabel::beginEditing(QQuickItem *anchor, const QFont &font, const QString &name,
                                        bool leading, bool trailing) {
    if (!anchor || editing())
        return;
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
    style.horizontalPadding = 12;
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
    if (object == m_popup && (event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
        if (event->type() == QEvent::Hide && !m_closingFromAnchor && m_anchor &&
            QGuiApplication::mouseButtons().testFlag(Qt::LeftButton) &&
            m_anchor->contains(m_anchor->mapFromGlobal(QCursor::pos())))
            m_ignoreNextOpen = true;
    }
    if (editing() && !m_editor->menuVisible()) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const auto *widget = qobject_cast<QWidget *>(object);
            if ((widget && m_owner && widget->window() != m_owner->window()) ||
                !m_editor->contains(mouse->globalPosition()))
                m_editor->submit();
        } else if (event->type() == QEvent::Wheel ||
                   (event->type() == QEvent::Hide && object == m_owner)) {
            m_editor->submit();
        }
    }
    return QObject::eventFilter(object, event);
}
