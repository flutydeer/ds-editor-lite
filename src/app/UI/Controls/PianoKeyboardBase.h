#ifndef PIANOKEYBOARDBASE_H
#define PIANOKEYBOARDBASE_H

#include "PianoKeyboardItem.h"

#include <QQuickWidget>

class QuickWidgetPresentation;

// Connects the Quick control to the widget layout, theme and enclosing scroll area.
class PianoKeyboardBase : public QQuickWidget {
    Q_OBJECT
    Q_PROPERTY(QColor whiteKeyColor READ whiteKeyColor WRITE setWhiteKeyColor)
    Q_PROPERTY(QColor blackKeyColor READ blackKeyColor WRITE setBlackKeyColor)
    Q_PROPERTY(QColor dividerColor READ dividerColor WRITE setDividerColor)

public:
    QColor whiteKeyColor() const;
    void setWhiteKeyColor(const QColor &color);
    QColor blackKeyColor() const;
    void setBlackKeyColor(const QColor &color);
    QColor dividerColor() const;
    void setDividerColor(const QColor &color);
    void setHoveredKeyIndex(int key);
    void setTrackColorIndex(int index);
    void setHeldKey(int key, bool held);
    void clearHeldKeys();
    bool isKeyHeld(int key) const;
    void attachQuickPresentation(QQuickItem *slot);

public slots:
    void setKeyRange(double top, double bottom);
    void refreshThemeColors();

signals:
    void wheelScroll(QWheelEvent *event);

protected:
    explicit PianoKeyboardBase(PianoKeyboardItem *item, QWidget *parent,
                               bool detachable = false);
    bool event(QEvent *event) override;
    PianoKeyboardItem *const m_item;

private:
    int m_trackColorIndex = 0;
    QuickWidgetPresentation *m_presentation = nullptr;
};

#endif // PIANOKEYBOARDBASE_H
