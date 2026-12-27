#pragma once

#include <lite/Core/SingletonRegistry.h>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

class QuickInlineTextEdit;
class TransportPopupWindow;

class PopupInlineEditLabel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(bool editing READ editing NOTIFY editingChanged)
    Q_PROPERTY(bool popupOpen READ popupOpen NOTIFY popupOpenChanged)
public:
    explicit PopupInlineEditLabel(QObject *owner);

    QString text() const {
        return m_text;
    }

    void setText(const QString &text);
    bool popupOpen() const;
    bool editing() const;
    Q_INVOKABLE void press(QQuickItem *anchor, bool immediate);
    Q_INVOKABLE void beginEditing(QQuickItem *anchor, const QFont &font, const QString &name,
                                  bool leading, bool trailing);
signals:
    void popupAboutToShow();
    void popupOpenChanged();
    void editingStarted();
    void editingChanged();
    void textChanged();

protected:
    void setPopupWindow(TransportPopupWindow *popup);

    virtual void preparePopup() {
    }

    virtual void presentPopup(const QPoint &position) = 0;
    virtual void submitText(const QString &text) = 0;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void cancelPendingOpen();
    void openPopup();
    void endEditing(const QString &draft, bool submit);
    QObject *const m_owner;
    const SingletonRegistry::Context m_context;
    QPointer<TransportPopupWindow> m_popup;
    QPointer<QQuickItem> m_anchor;
    QPointer<QuickInlineTextEdit> m_editor;
    QPointer<QWindow> m_pendingWindow;
    QTimer m_clickTimer;
    QString m_text;
    QString m_initialText;
};
