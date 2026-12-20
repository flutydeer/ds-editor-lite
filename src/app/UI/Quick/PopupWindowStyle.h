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
    Q_PROPERTY(qreal motionScale READ motionScale NOTIFY motionScaleChanged)
public:
    enum Profile { Standard, ParameterSelector, ScrollMenu };
    Q_ENUM(Profile)

    explicit PopupWindowStyle(QObject *parent = nullptr);
    static bool consumeTouchMouse(QEvent *event);
    Q_INVOKABLE QPointF below(QQuickItem *anchor, QSizeF size) const;
    Q_INVOKABLE static ChoiceMetrics choiceMetrics(const QFont &font);
    Q_INVOKABLE QRectF placeChoice(QQuickItem *selector, int count, int padding,
                                   const ChoiceMetrics &metrics) const;
    Q_INVOKABLE static int menuPadding(const QColor &surface);
    Q_INVOKABLE static QColor popupSurface(const QColor &surface, bool light);
    Q_INVOKABLE static QQuickItem *workspaceBackdrop(QQuickItem *item);
    Q_INVOKABLE static bool blurAvailable(QQuickItem *item);
    Q_INVOKABLE void watchPopup(QObject *popup);
    Q_INVOKABLE void unwatchPopup(QObject *popup);
    // True while a Popup.Item tracked by watchPopup() is visible in the window.
    // Window-level shortcuts and mnemonics must yield to such a popup.
    [[nodiscard]] static bool hasOpenPopup(const QWindow *window);
    [[nodiscard]] qreal motionScale() const;

signals:
    void motionScaleChanged();
};
