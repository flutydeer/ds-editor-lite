#ifndef PIANOROLLKEYBOARDITEM_H
#define PIANOROLLKEYBOARDITEM_H

#include "UI/Controls/PianoKeyboardItem.h"
#include <QPointer>

class QQuickWindow;

// Connects the piano roll's vertical key bed to the project's MIDI output.
class PianoRollKeyboardItem final : public PianoKeyboardItem {
    Q_OBJECT

public:
    explicit PianoRollKeyboardItem(QQuickItem *parent = nullptr);
    ~PianoRollKeyboardItem() override;
    void setTrackColorIndex(int index);

protected:
    int keyAtPosition(const QPointF &pos) const override;
    QRectF keyBounds(int key) const override;
    void paintKeyboard(QPainter &painter) const override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    [[nodiscard]] QPointF textureOffset() const;
    void updateAppearance();
    void bindWindow(QQuickWindow *window);
    [[nodiscard]] double pixelsPerBlackKey() const;
    [[nodiscard]] double pixelsPerWhiteKey() const;
    [[nodiscard]] double blackKeyY(double key) const;
    [[nodiscard]] double closestBlackKeyY(double key) const;
    [[nodiscard]] double whiteKeyY(double key) const;
    void drawWhiteKeyOverlay(QPainter &painter, int keyIndex, int alpha) const;
    void drawBlackKeyOverlay(QPainter &painter, int keyIndex, int alpha) const;
    QPointer<QQuickWindow> m_inputWindow;
    int m_trackColorIndex = 0;
};

#endif // PIANOROLLKEYBOARDITEM_H
