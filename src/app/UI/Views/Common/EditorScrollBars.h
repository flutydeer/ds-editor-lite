#pragma once

#include <lite/GUI/Controls/OverlayScrollBarVisual.h>
#include <lite/GUI/Controls/WheelInputController.h>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>

class EditorScrollBar : public QQuickItem, public OverlayScrollBarVisual {
    Q_OBJECT
    Q_PROPERTY(Qt::Orientation orientation MEMBER m_orientation NOTIFY metricsChanged)
    Q_PROPERTY(int value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(int minimumValue READ minimum CONSTANT)
    Q_PROPERTY(int maximumValue READ maximum NOTIFY metricsChanged)
    Q_PROPERTY(int stepSize READ singleStep NOTIFY metricsChanged)
    Q_PROPERTY(bool persistent READ persistent WRITE setPersistent NOTIFY metricsChanged)
    Q_PROPERTY(QColor handleFill MEMBER m_handleFill NOTIFY metricsChanged)
    Q_PROPERTY(QColor handleHover MEMBER m_handleHover NOTIFY metricsChanged)
    Q_PROPERTY(QColor handlePressed MEMBER m_handlePressed NOTIFY metricsChanged)
    Q_PROPERTY(QRectF handleBounds READ handleBounds NOTIFY handleChanged)
    Q_PROPERTY(qreal handleRadius READ handleRadius NOTIFY handleChanged)
    Q_PROPERTY(QColor handleTint READ handleTint NOTIFY handleChanged)
    Q_PROPERTY(bool nativeMenuFrame READ nativeMenuFrame CONSTANT)
public:
    explicit EditorScrollBar(QQuickItem *parent = nullptr, Qt::Orientation orientation = Qt::Horizontal);
    ~EditorScrollBar() override;

    Qt::Orientation orientation() const {
        return m_orientation;
    }

    int value() const {
        return m_value;
    }

    int minimum() const {
        return 0;
    }

    int maximum() const {
        return m_maximum;
    }

    int pageStep() const {
        return m_page;
    }

    int singleStep() const {
        return m_step;
    }

    bool interacting() const {
        return m_interaction != Interaction::None || m_contextPressed;
    }

    Q_INVOKABLE void setMetrics(int maximum, int page, int singleStep, int value);
    Q_INVOKABLE void showActivity() { OverlayScrollBarVisual::showActivity(); }

    bool persistent() const {
        return m_persistent;
    }

    void setPersistent(bool value);

    QRectF handleBounds() const;
    qreal handleRadius() const;
    QColor handleTint() const;

    void setValue(int value);

    void setRevealOnRangeChange(bool reveal) {
        m_revealOnRangeChange = reveal;
    }

    Q_INVOKABLE void scrollToPointer();
    Q_INVOKABLE void moveByPage(int direction);
    Q_INVOKABLE void moveByStep(int direction);
    bool nativeMenuFrame() const;
    Q_INVOKABLE int menuTextHeight(const QFont &font) const;
    Q_INVOKABLE void styleMenuWindow(QQuickItem *content) const;

signals:
    void valueChanged();
    void metricsChanged();
    void handleChanged();
    void menuRequested(QPointF position);
    void interactionStarted();

private:
    friend class EditorScrollBars;
    enum class Interaction { None, Drag, Page };
    qreal axisPosition(QPointF position) const;
    QRectF thumb() const;
    int valueAt(qreal leading) const;
    void beginAt(QPointF point, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    void moveAt(QPointF point);
    void endInteraction();
    void repeatPage();
    bool thumbHovered() const;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;
    bool openMenu(QContextMenuEvent *event);
    Qt::Orientation m_orientation = Qt::Horizontal;
    int m_value = 0;
    int m_maximum = 0;
    bool m_revealOnRangeChange = true;
    int m_page = 1;
    int m_step = 1;
    Interaction m_interaction = Interaction::None;
    bool m_contextPressed = false;
    bool m_persistent = false, m_pointerInside = false;
    QColor m_handleFill, m_handleHover, m_handlePressed;
    int m_touchId = -1;
    qreal m_gripOffset = 0;
    qreal m_pointer = 0;
    qreal m_menuPosition = 0;
    int m_pageDirection = 0;
    qreal m_wheelRemainder = 0;
    WheelInput::DeviceState m_wheelDevice;
    QTimer m_repeat;
};

class EditorScrollBars final : public QObject {
    Q_OBJECT
public:
    explicit EditorScrollBars(QQuickItem &viewport);

    template <typename Canvas>
    void bind(Canvas &canvas) {
        const auto refresh = [this, &canvas] {
            setMetrics(canvas.scrollContentSize(), canvas.scrollOffset(), canvas.scrollSteps());
        };
        connect(&canvas, &Canvas::scrollMetricsChanged, this, refresh);
        connect(this, &EditorScrollBars::offsetChangeRequested, &canvas, &Canvas::setScrollOffset);
        refresh();
    }

    void setMetrics(const QSizeF &content, const QPointF &offset, const QSizeF &steps = {});
    bool handleDirectEvent(QEvent *event);
    bool routesPointerEvent(QEvent *event);

    EditorScrollBar *horizontalBar() const {
        return m_horizontal;
    }

    EditorScrollBar *verticalBar() const {
        return m_vertical;
    }

signals:
    void offsetChangeRequested(QPointF offset);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    EditorScrollBar *barAt(QPointF point) const;
    void updateGeometry();
    void showActivity();
    QQuickItem &m_viewport;
    EditorScrollBar *m_horizontal;
    EditorScrollBar *m_vertical;
    QPointer<EditorScrollBar> m_penBar;
    QPointer<QQuickWindow> m_window;
    QSizeF m_content;
    QPointF m_offset;
    QSizeF m_steps;
    bool m_updating = false;
};
