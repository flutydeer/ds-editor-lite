#pragma once

#include <QPointer>
#include <QQuickItem>

class ContextMenuTarget : public QObject {
    Q_OBJECT
    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged REQUIRED)
    Q_PROPERTY(QQuickItem *hitArea READ hitArea WRITE setHitArea NOTIFY hitAreaChanged)

public:
    using QObject::QObject;
    QQuickItem *target() const { return m_target; }
    void setTarget(QQuickItem *target);
    QQuickItem *hitArea() const { return m_hitArea; }
    void setHitArea(QQuickItem *hitArea);

signals:
    void targetChanged();
    void hitAreaChanged();
    void requested(const QPointF &position);
    void keyboardRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointer<QQuickItem> m_target;
    QPointer<QQuickItem> m_hitArea;
};
