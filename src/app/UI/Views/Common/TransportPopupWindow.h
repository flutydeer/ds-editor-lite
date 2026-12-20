#pragma once

#include "EditorPopupWindow.h"
#include <QFont>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>

class TransportPopupWindow : public EditorPopupWindow {
    Q_OBJECT
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
public:
    explicit TransportPopupWindow(QObject *owner);
    void setPresentationAnchor(QQuickItem *anchor);
    void restoreOwnerFocus();
    Q_INVOKABLE void cancelEditing();
    QFont controlFont() const;
signals:
    void appearanceChanged();
    void languageChanged();

protected:
    void showFormAt(const QPoint &globalPosition, const QUrl &source,
                    const QVariantMap &properties);
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    QObject *const m_owner;
    QPointer<QQuickItem> m_presentationAnchor;
};
