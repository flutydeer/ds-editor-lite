#include "TransportPopupWindow.h"
#include "UI/Utils/EditorQmlEngine.h"

#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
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
    : QQuickView(&sharedEditorQmlEngine(), nullptr), m_owner(owner) {
    installEditorQuickIcons(*engine());
    QObject::setParent(owner);
    ObjectContext::bind(this);
    if (owner)
        owner->installEventFilter(this);
    setFlags(Qt::Popup | Qt::NoDropShadowWindowHint);
    setResizeMode(SizeRootObjectToView);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TransportPopupWindow::appearanceChanged);
    connect(this, &TransportPopupWindow::appearanceChanged, this,
            [this] { setColor(colors().value(QStringLiteral("surface.popup")).value<QColor>()); });
    connect(this, &TransportPopupWindow::languageChanged, engine(), &QQmlEngine::retranslate);
    setColor(colors().value(QStringLiteral("surface.popup")).value<QColor>());
}

QFont TransportPopupWindow::controlFont() const {
    return QGuiApplication::font();
}

void TransportPopupWindow::setPresentationAnchor(QQuickItem *anchor) {
    if (m_presentationAnchor == anchor)
        return;
    if (isVisible())
        close();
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
    if (object == m_owner) {
        if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange)
            emit appearanceChanged();
        else if (event->type() == QEvent::LanguageChange || event->type() == QEvent::LocaleChange)
            emit languageChanged();
    }
    return QQuickView::eventFilter(object, event);
}

void TransportPopupWindow::showFormAt(const QPoint &globalPos, const QUrl &source,
                                      const QVariantMap &properties) {
    if (!rootObject()) {
        setInitialProperties(properties);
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
    auto *host = quickRenderWindow(m_presentationAnchor);
    if (!host)
        host = qobject_cast<QWindow *>(m_owner);
    setTransientParent(host);
    m_formAnchor = globalPos;
    if (auto *display = QGuiApplication::screenAt(globalPos))
        setScreen(display);
    fitFormAtAnchor();
    show();
    raise();
    requestActivate();
    WindowFrameUtils::applyPopupEffects(*this);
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

bool TransportPopupWindow::event(QEvent *event) {
    if (event->type() == QEvent::WindowDeactivate && isVisible()) {
        QTimer::singleShot(0, this, [this] {
            for (auto *window = QGuiApplication::focusWindow(); window;
                 window = window->transientParent())
                if (window == this)
                    return;
            close();
        });
    }
    return QQuickView::event(event);
}

void TransportPopupWindow::mousePressEvent(QMouseEvent *event) {
    if (!QRectF(QPointF(), size()).contains(event->position())) {
        const bool onAnchor = m_presentationAnchor &&
                              m_presentationAnchor->contains(
                                  m_presentationAnchor->mapFromGlobal(event->globalPosition()));
        close();
        if (onAnchor)
            restoreOwnerFocus();
        event->accept();
        return;
    }
    QQuickView::mousePressEvent(event);
}

void TransportPopupWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && rootObject()) {
        bool dismissed = false;
        QMetaObject::invokeMethod(rootObject(), "dismissMenu", Q_RETURN_ARG(bool, dismissed));
        if (!dismissed) {
            QMetaObject::invokeMethod(rootObject(), "discardEditing");
            close();
            restoreOwnerFocus();
        }
        event->accept();
        return;
    }
    QQuickView::keyPressEvent(event);
}

QVariantMap TransportPopupWindow::colors() {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto token : {"surface.window",
                             "surface.panel",
                             "surface.popup",
                             "surface.input",
                             "text.primary",
                             "text.secondary",
                             "accent.subtle",
                             "surface.raised",
                             "text.emphasis",
                             "text.accent",
                             "selection.fill",
                             "selection.text",
                             "selection.textFill",
                             "border.strong",
                             "accent.default",
                             "control.fill.default",
                             "control.fill.hover",
                             "control.fill.pressed",
                             "control.fill.disabled",
                             "control.border.default",
                             "control.border.focus",
                             "control.foreground.default",
                             "control.foreground.pressed",
                             "control.foreground.disabled"})
        result.insert(QString::fromLatin1(token), theme->semanticColor(QString::fromLatin1(token)));
    return result;
}
