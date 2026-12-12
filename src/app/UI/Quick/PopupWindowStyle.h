#pragma once

#include <QColor>
#include <QImage>
#include <QObject>
#include <QQuickItem>
#include <QQuickWindow>

struct ChoiceMetrics {
    Q_GADGET
    Q_PROPERTY(int rowHeight MEMBER rowHeight)
    Q_PROPERTY(int labelInset MEMBER labelInset)
    Q_PROPERTY(bool menuStyle MEMBER menuStyle)
public:
    int rowHeight = 0;
    int labelInset = 0;
    bool menuStyle = false;

    bool operator==(const ChoiceMetrics &) const = default;
};

struct ChoicePlacement {
    Q_GADGET
    Q_PROPERTY(QRectF bounds MEMBER bounds)
    Q_PROPERTY(QImage backdrop MEMBER backdrop)
public:
    QRectF bounds;
    QImage backdrop;
};

class PopupWindowStyle final : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE bool configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                     QVariant initialPosition);
    Q_INVOKABLE QPointF below(QQuickItem *anchor, QSizeF size) const;
    Q_INVOKABLE static ChoiceMetrics choiceMetrics(const QFont &font, const QString &text);
    Q_INVOKABLE ChoicePlacement placeChoice(QQuickItem *selector, int count, int currentIndex,
                                            int padding, const ChoiceMetrics &metrics) const;
    Q_INVOKABLE int menuRowHeight(const QFont &font) const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
};
