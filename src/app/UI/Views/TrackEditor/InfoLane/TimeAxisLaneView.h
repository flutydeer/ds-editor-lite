#ifndef TIMEAXISLANEVIEW_H
#define TIMEAXISLANEVIEW_H

#include "InfoLaneView.h"

class TimeAxisLaneView final : public InfoLaneView {
    Q_OBJECT
    Q_PRIVATE_PROPERTY(m_item, QColor minorTextColor READ minorTextColor WRITE setMinorTextColor)
public:
    explicit TimeAxisLaneView(QWidget *parent = nullptr, bool detachable = false);
    using Division = InfoLaneItem::Division;
    [[nodiscard]] QList<Division> divisionsInView() const;
};

#endif // TIMEAXISLANEVIEW_H
