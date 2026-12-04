#ifndef TIMESIGNATURELANEVIEW_H
#define TIMESIGNATURELANEVIEW_H

#include "InfoLaneView.h"

class TimeSignatureLaneView final : public InfoLaneView {
    Q_OBJECT
public:
    explicit TimeSignatureLaneView(QWidget *parent = nullptr, bool detachable = false);
};

#endif // TIMESIGNATURELANEVIEW_H
