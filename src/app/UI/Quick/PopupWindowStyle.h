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
    enum Profile { Standard, ParameterSelector, ScrollMenu };
    Q_ENUM(Profile)

    explicit PopupWindowStyle(QObject *parent = nullptr);
    static bool consumeTouchMouse(QEvent *event);
    Q_INVOKABLE static bool usesNativeFrame(const QColor &surface);
    Q_INVOKABLE static bool adoptGraphics(QQuickWindow *window, QQuickWindow *owner = nullptr);
    Q_INVOKABLE static bool warmUpPopup(QObject *popup, QQuickItem *anchor);
    Q_INVOKABLE static bool isWarmingUp();
    static int warmUpWindow(QQuickWindow *window);
    static void prepareSurface(QQuickWindow &window, const QColor &surface,
                               Profile profile = Standard);
    Q_INVOKABLE bool configureWindow(QQuickWindow *window, QQuickWindow *owner, QColor surface,
                                     QVariant initialPosition, Profile profile);
    Q_INVOKABLE QPointF below(QQuickItem *anchor, QSizeF size) const;
    Q_INVOKABLE static ChoiceMetrics choiceMetrics(const QFont &font);
    Q_INVOKABLE QRectF placeChoice(QQuickItem *selector, int count,
                                    int padding, const ChoiceMetrics &metrics) const;
    Q_INVOKABLE static int menuPadding(const QColor &surface);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;

    QObject *const m_standardCorners;
    QObject *const m_smallCorners;
};
