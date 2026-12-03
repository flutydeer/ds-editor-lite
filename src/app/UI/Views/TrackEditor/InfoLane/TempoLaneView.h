#ifndef TEMPOLANEVIEW_H
#define TEMPOLANEVIEW_H

#include "InfoLaneView.h"

class TempoLaneView final : public InfoLaneView {
    Q_OBJECT
public:
    explicit TempoLaneView(QWidget *parent = nullptr, bool detachable = false);

private:
    void openEditorFor(int tick);
    void openMarkerMenu(int tick, const QPoint &globalPos);
};

#endif // TEMPOLANEVIEW_H
