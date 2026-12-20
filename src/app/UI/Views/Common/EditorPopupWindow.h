#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QVariantMap>

class QWindow;

// Hosts a popup form inside its owning window's overlay. The historical class
// name is kept so existing controllers and tests do not need a second type.
class EditorPopupWindow : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool visible READ isVisible NOTIFY visibleChanged)
public:
    explicit EditorPopupWindow(QObject *parent = nullptr);
    ~EditorPopupWindow() override;

    [[nodiscard]] bool isVisible() const;

    [[nodiscard]] bool isExposed() const {
        return isVisible();
    }

    [[nodiscard]] QQuickItem *rootObject() const {
        return m_form.data();
    }

    [[nodiscard]] QWindow *transientParent() const;

    [[nodiscard]] QQuickWindow *ownerWindow() const {
        return m_ownerWindow.data();
    }

    Q_INVOKABLE void close();

signals:
    void visibleChanged();
    void closed();
    void escapePressed();

protected:
    bool createForm(const QUrl &source, const QVariantMap &properties);
    bool ensureOverlay(QWindow *owner);
    bool openOverlay(const QPointF &windowPosition);
    void setOverlayPosition(const QPointF &windowPosition);

    virtual void popupClosed() {
    }

private slots:
    void handleClosed();

private:
    QPointer<QQuickItem> m_form;
    QPointer<QQuickItem> m_host;
    QPointer<QQuickWindow> m_ownerWindow;
    bool m_dismissed = false;
};
