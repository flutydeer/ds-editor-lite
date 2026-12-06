#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QVariantMap>
#include <QWindow>

class TextContextTarget : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickItem *editor READ editor WRITE setEditor NOTIFY editorChanged REQUIRED)
    Q_PROPERTY(QQuickItem *hitArea READ hitArea WRITE setHitArea NOTIFY hitAreaChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
    Q_PROPERTY(QVariantMap shortcuts READ shortcuts CONSTANT)

public:
    explicit TextContextTarget(QObject *parent = nullptr);

    QQuickItem *editor() const { return m_editor; }
    void setEditor(QQuickItem *editor);
    QQuickItem *hitArea() const { return m_hitArea; }
    void setHitArea(QQuickItem *hitArea);
    QVariantMap colors() const;
    QVariantMap shortcuts() const;
    Q_INVOKABLE bool popupHasFocus(QWindow *popup) const;
    Q_INVOKABLE bool restoreEditorFocus(QWindow *popup, bool commandSelected);

signals:
    void editorChanged();
    void hitAreaChanged();
    void colorsChanged();
    void requested(const QPointF &position);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointF caretPosition() const;
    QPointer<QQuickItem> m_editor;
    QPointer<QQuickItem> m_hitArea;
    QMetaObject::Connection m_focusRecovery;
};
