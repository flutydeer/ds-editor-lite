#ifndef INFOLANEHEADERVIEW_H
#define INFOLANEHEADERVIEW_H

#include "InfoLaneItem.h"
#include <QQuickWidget>

class QuickWidgetPresentation;

class InfoLaneHeaderView : public QQuickWidget {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_item, QColor textColor READ textColor WRITE setTextColor)

public:
    explicit InfoLaneHeaderView(QWidget *parent = nullptr, bool detachable = false);
    void attachQuickPresentation(QQuickItem *slot);
    void setTitle(const QString &title);
    void setTitleMargins(int left, int right);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;

private:
    InfoLaneItem *const m_item;
    QuickWidgetPresentation *m_presentation = nullptr;
    std::function<QImage()> m_widgetBackground;
};

#endif // INFOLANEHEADERVIEW_H
