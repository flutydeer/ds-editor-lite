#ifndef INFOLANEHEADERVIEW_H
#define INFOLANEHEADERVIEW_H

#include "InfoLaneItem.h"
#include <QQuickWidget>

class InfoLaneHeaderView : public QQuickWidget {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_item, QColor textColor READ textColor WRITE setTextColor)

public:
    explicit InfoLaneHeaderView(QWidget *parent = nullptr);
    void setTitle(const QString &title);
    void setTitleMargins(int left, int right);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;

private:
    InfoLaneItem *const m_item;
};

#endif // INFOLANEHEADERVIEW_H
