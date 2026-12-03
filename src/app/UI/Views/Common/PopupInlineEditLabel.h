#pragma once

#include <lite/Core/SingletonRegistry.h>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

class QWidget;
class QWindow;

class PopupInlineEditLabel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(bool popupOpen READ popupOpen NOTIFY popupOpenChanged)
public:
    explicit PopupInlineEditLabel(QWidget *owner);

    QString text() const {
        return m_text;
    }

    void setText(const QString &text);
    bool popupOpen() const;
    Q_INVOKABLE void press(QQuickItem *anchor, bool immediate);
    Q_INVOKABLE void beginEditing(QQuickItem *anchor);
    Q_INVOKABLE void endEditing(const QString &draft, bool submit);
signals:
    void popupAboutToShow();
    void editingStarted();
    void finishRequested();
    void textChanged();
    void popupOpenChanged();

protected:
    void setPopupWindow(QWindow *popup);

    virtual void preparePopup() {
    }

    virtual void presentPopup(const QPoint &position) = 0;
    virtual void submitText(const QString &text) = 0;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void openPopup();
    QWidget *const m_owner;
    const SingletonRegistry::Context m_context;
    QPointer<QWindow> m_popup;
    QPointer<QQuickItem> m_anchor;
    QPointer<QQuickItem> m_editAnchor;
    QTimer m_clickTimer;
    QString m_text;
    QString m_initialText;
    bool m_ignoreNextOpen = false;
    bool m_closingFromAnchor = false;
};
