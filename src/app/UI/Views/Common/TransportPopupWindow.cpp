#include "TransportPopupWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include <lite/Support/ObjectContext.h>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <cmath>

TransportPopupWindow::TransportPopupWindow(QObject *owner) : m_owner(owner) {
    QObject::setParent(owner);
    ObjectContext::bind(this);
    if (owner)
        owner->installEventFilter(this);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TransportPopupWindow::appearanceChanged);
    connect(this, &TransportPopupWindow::languageChanged, &sharedEditorQmlEngine(),
            &QQmlEngine::retranslate);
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
    QPointer<QQuickWindow> owner = ownerWindow();
    QTimer::singleShot(0, this, [this, owner] {
        if (isVisible() || !owner || !owner->isVisible() || QGuiApplication::modalWindow())
            return;
        if (QGuiApplication::focusWindow() != owner)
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
    return QObject::eventFilter(object, event);
}

void TransportPopupWindow::showFormAt(const QPoint &globalPos, const QUrl &source,
                                      const QVariantMap &properties) {
    auto *anchor = m_presentationAnchor.data();
    auto *owner = qobject_cast<QQuickWindow *>(quickItemWindow(anchor));
    if (!owner)
        return;
    if (!ensureOverlay(owner))
        return;
    if (!rootObject()) {
        auto initial = properties;
        initial.insert("transport", QVariant::fromValue(this));
        if (!createForm(source, initial))
            return;
    }
    auto *content = rootObject();
    if (!content)
        return;

    auto *root = owner->contentItem();
    auto position = root->mapFromGlobal(QPointF(globalPos));
    if (anchor) {
        const auto top = root->mapFromItem(anchor, QPointF(0, 0)).y();
        const auto height = std::ceil(content->implicitHeight());
        if (position.y() + height > root->height() - 8 && top - height >= 8)
            position.setY(top - height);
    }
    openOverlay(position);
}

void TransportPopupWindow::cancelEditing() {
    close();
    restoreOwnerFocus();
}
