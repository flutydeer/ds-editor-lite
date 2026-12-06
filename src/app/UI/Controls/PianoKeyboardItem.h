#ifndef PIANOKEYBOARDITEM_H
#define PIANOKEYBOARDITEM_H

#include <QFont>
#include <QQuickPaintedItem>
#include <QSet>

class PianoKeyboardItem : public QQuickPaintedItem {
    Q_OBJECT

public:
    explicit PianoKeyboardItem(QQuickItem *parent = nullptr);
    ~PianoKeyboardItem() override;

    QColor whiteKeyColor() const;
    void setWhiteKeyColor(const QColor &color);
    QColor blackKeyColor() const;
    void setBlackKeyColor(const QColor &color);
    QColor dividerColor() const;
    void setDividerColor(const QColor &color);
    void setHighlightColor(const QColor &color);
    void setKeyboardFont(const QFont &font);
    void setHoveredKeyIndex(int key);
    void setHeldKey(int key, bool held);
    void clearHeldKeys();
    bool isKeyHeld(int key) const;
    void setKeyRange(double top, double bottom);
    void cancelPointer();

signals:
    void noteOn(int key);
    void noteOff(int key);
    void wheelScroll(QWheelEvent *event);

protected:
    virtual int keyAtPosition(const QPointF &position) const = 0;
    virtual void paintKeyboard(QPainter &painter) const = 0;
    virtual void keyRangeChanged();

    void paint(QPainter *painter) final;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) final;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void wheelEvent(QWheelEvent *event) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

    [[nodiscard]] QColor overlayColor(int alpha) const;
    static constexpr qreal penWidth = 1;
    double m_top = 0;
    double m_bottom = 127;
    QColor m_whiteKeyColor{218, 219, 224};
    QColor m_blackKeyColor{59, 63, 71};
    QColor m_dividerColor{170, 172, 181};
    QFont m_keyboardFont;
    int m_hoveredKeyIndex = -1;
    int m_pressedKeyIndex = -1;
    QSet<int> m_heldKeys;

private:
    [[nodiscard]] QPointF textureOffset() const;
    void hoverAt(const QPointF &position);
    void setPressedKey(int key);
    int m_touchId = -1;
    QColor m_highlightColor;
};

#endif // PIANOKEYBOARDITEM_H
