#pragma once

#include "EditorPopupWindow.h"
#include <QFont>
#include <QPointer>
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
    void escapePressed();
    void appearanceChanged();
    void languageChanged();

protected:
    bool ensureFormLoaded(const QUrl &source, const QVariantMap &properties);
    void showFormAt(const QPoint &globalPosition);
    bool prepareWarmUpContent() override;
    virtual bool ensureForm() = 0;
    bool eventFilter(QObject *object, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    void fitFormAtAnchor(const QSize &minimum = {});

    QObject *const m_owner;
    QPointer<QQuickItem> m_presentationAnchor;
    QPoint m_formAnchor;
};
