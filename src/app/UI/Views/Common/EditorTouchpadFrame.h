#pragma once

#include <QPointF>

// One precision touchpad frame, reduced to what a two-finger gesture needs from
// it.
//
// Windows sends the frame as one pointer message per contact, and a contact that
// has just lifted stays in the report that ends it, with POINTER_FLAG_UP set.
// The record count therefore overstates how many fingers are still on the pad: a
// gesture whose fingers lift together still arrives as two records. The gesture
// has to read each record's release flag, or the report that ends the stroke
// looks like one more frame of it and the stroke never finishes.
namespace EditorTouchpadFrame {

    struct Contact {
        // Position on the pad surface in himetric units, 0.01 mm each.
        QPointF position;
        // False once the platform reports the contact as lifted.
        bool down = true;
    };

    // The contacts that make up a two-finger gesture: the indexes of the first two
    // records that are still down, in frame order. False when fewer than two
    // contacts remain down, which makes the frame the one that ends the stroke.
    inline bool livePair(const Contact *contacts, int count, int &first, int &second) {
        bool haveFirst = false;
        for (int index = 0; index < count; ++index) {
            if (!contacts[index].down)
                continue;
            if (!haveFirst) {
                first = index;
                haveFirst = true;
                continue;
            }
            second = index;
            return true;
        }
        return false;
    }

} // namespace EditorTouchpadFrame
