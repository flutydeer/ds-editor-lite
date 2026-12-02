#ifndef PIANOKEYBOARDVIEW_H
#define PIANOKEYBOARDVIEW_H

#include "UI/Controls/PianoKeyboardBase.h"

class PianoRollKeyboardItem final : public PianoKeyboardItem {
public:
    explicit PianoRollKeyboardItem(QQuickItem *parent = nullptr);

protected:
    int keyAtPosition(const QPointF &pos) const override;
    QRectF keyBounds(int key) const override;
    void paintKeyboard(QPainter &painter) const override;

private:
    [[nodiscard]] double pixelsPerBlackKey() const;
    [[nodiscard]] double pixelsPerWhiteKey() const;
    [[nodiscard]] double blackKeyY(double key) const;
    [[nodiscard]] double closestBlackKeyY(double key) const;
    [[nodiscard]] double whiteKeyY(double key) const;
    void drawWhiteKeyOverlay(QPainter &painter, int keyIndex, int alpha) const;
    void drawBlackKeyOverlay(QPainter &painter, int keyIndex, int alpha) const;
};

/// Connects the piano roll's vertical key bed to the project's MIDI output.
class PianoKeyboardView : public PianoKeyboardBase {
    Q_OBJECT
public:
    explicit PianoKeyboardView(QWidget *parent = nullptr);
};

#endif // PIANOKEYBOARDVIEW_H
