#include "EditorPopupWindow.h"

#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QUrl>
#include <QVariant>

EditorPopupWindow::EditorPopupWindow(QObject *parent) : QObject(parent) {
}

EditorPopupWindow::~EditorPopupWindow() {
    if (m_host) {
        if (m_form) {
            m_form->setParent(this);
            m_form->setParentItem(nullptr);
        }
        delete m_host.data();
        m_host.clear();
    }
    delete m_form.data();
}

bool EditorPopupWindow::isVisible() const {
    return !m_dismissed && m_host && m_host->property("popupVisible").toBool();
}

QWindow *EditorPopupWindow::transientParent() const {
    return m_ownerWindow.data();
}

void EditorPopupWindow::close() {
    if (!m_host || m_dismissed)
        return;
    m_dismissed = true;
    emit visibleChanged();
    QMetaObject::invokeMethod(m_host.data(), "close");
}

bool EditorPopupWindow::createForm(const QUrl &source, const QVariantMap &properties) {
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, source, QQmlComponent::PreferSynchronous);
    auto *object = component.createWithInitialProperties(properties);
    auto *item = qobject_cast<QQuickItem *>(object);
    if (!item) {
        qWarning().noquote() << "Could not create popup form" << source << component.errorString();
        delete object;
        return false;
    }
    QQmlEngine::setObjectOwnership(item, QQmlEngine::CppOwnership);
    delete m_form.data();
    m_form = item;
    if (m_host) {
        m_form->setParent(m_host);
        m_host->setProperty("form", QVariant::fromValue(static_cast<QObject *>(m_form.data())));
    } else {
        m_form->setParent(this);
        m_form->setParentItem(nullptr);
    }
    return true;
}

bool EditorPopupWindow::ensureOverlay(QWindow *owner) {
    auto *scene = qobject_cast<QQuickWindow *>(owner);
    if (!scene || !scene->contentItem())
        return false;
    if (m_host && m_ownerWindow == scene)
        return true;
    if (m_host) {
        if (m_form) {
            m_form->setParent(this);
            m_form->setParentItem(nullptr);
        }
        delete m_host.data();
        m_host.clear();
    }

    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/OverlayPopup.qml")),
                            QQmlComponent::PreferSynchronous);
    auto *host = qobject_cast<QQuickItem *>(component.create());
    if (!host) {
        qWarning().noquote() << "Could not create editor popup host:" << component.errorString();
        return false;
    }
    QQmlEngine::setObjectOwnership(host, QQmlEngine::CppOwnership);
    host->setParent(this);
    host->setParentItem(scene->contentItem());
    host->setProperty("ownerRoot",
                      QVariant::fromValue(static_cast<QObject *>(scene->contentItem())));
    connect(host, SIGNAL(closed()), this, SLOT(handleClosed()));
    connect(host, SIGNAL(escapePressed()), this, SIGNAL(escapePressed()));
    connect(host, SIGNAL(visibilityChanged()), this, SIGNAL(visibleChanged()));

    m_host = host;
    m_ownerWindow = scene;
    if (m_form) {
        m_form->setParent(host);
        m_form->setParentItem(nullptr);
        host->setProperty("form", QVariant::fromValue(static_cast<QObject *>(m_form.data())));
    }
    return true;
}

bool EditorPopupWindow::openOverlay(const QPointF &windowPosition) {
    if (!m_host)
        return false;
    m_dismissed = false;
    m_host->setProperty("desiredPosition", windowPosition);
    return QMetaObject::invokeMethod(m_host.data(), "open");
}

void EditorPopupWindow::setOverlayPosition(const QPointF &windowPosition) {
    if (m_host)
        m_host->setProperty("desiredPosition", windowPosition);
}

void EditorPopupWindow::handleClosed() {
    if (isVisible())
        return;
    popupClosed();
    emit closed();
}
