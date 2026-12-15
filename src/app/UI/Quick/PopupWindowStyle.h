#pragma once

#include <QColor>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

struct ChoiceMetrics {
    Q_GADGET
    Q_PROPERTY(int rowHeight MEMBER rowHeight)
    Q_PROPERTY(int labelInset MEMBER labelInset)
public:
    int rowHeight = 0;
    int labelInset = 0;

    bool operator==(const ChoiceMetrics &) const = default;
};

class PopupWindowStyle final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                     QVariant initialPosition);
    Q_INVOKABLE QPointF below(QQuickItem *anchor, QSizeF size) const;
    Q_INVOKABLE static ChoiceMetrics choiceMetrics(const QFont &font);
    Q_INVOKABLE QRectF placeChoice(QQuickItem *selector, int count,
                                    int padding, const ChoiceMetrics &metrics) const;
    Q_INVOKABLE int menuRowHeight(const QFont &font) const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
};
