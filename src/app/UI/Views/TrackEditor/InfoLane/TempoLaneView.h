#ifndef TEMPOLANEVIEW_H
#define TEMPOLANEVIEW_H

#include "InfoLaneView.h"

class TempoLaneView final : public InfoLaneView {
    Q_OBJECT
public:
    explicit TempoLaneView(QWidget *parent = nullptr, bool detachable = false);
};

#endif // TEMPOLANEVIEW_H
