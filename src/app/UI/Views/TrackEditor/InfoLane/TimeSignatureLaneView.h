#ifndef TIMESIGNATURELANEVIEW_H
#define TIMESIGNATURELANEVIEW_H

#include "InfoLaneView.h"

class TimeSignatureLaneView final : public InfoLaneView {
    Q_OBJECT
public:
    explicit TimeSignatureLaneView(QWidget *parent = nullptr, bool detachable = false);

private:
    void openEditorFor(int barIndex);
    void openMarkerMenu(int barIndex, const QPoint &globalPos);
};

#endif // TIMESIGNATURELANEVIEW_H
