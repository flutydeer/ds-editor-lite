#pragma once

#include <QFont>
#include <QPointer>
#include <QQuickView>
#include <QVariantMap>

class TransportPopupWindow : public QQuickView {
    Q_OBJECT
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
public:
    explicit TransportPopupWindow(QObject *owner);
    void setPresentationAnchor(QQuickItem *anchor);
    void restoreOwnerFocus();
    QFont controlFont() const;
    static QVariantMap colors();
signals:
    void appearanceChanged();
    void languageChanged();

protected:
    void showFormAt(const QPoint &globalPosition, const QUrl &source,
                    const QVariantMap &properties);
    bool event(QEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

private:
    void fitFormAtAnchor(const QSize &minimum = {});

    QObject *const m_owner;
    QPointer<QQuickItem> m_presentationAnchor;
    QPoint m_formAnchor;
};
