#ifndef EDITORTOUCHPADPOINTERSOURCE_H
#define EDITORTOUCHPADPOINTERSOURCE_H

#include <QPointingDevice>

class QQuickItem;

// Precision touchpad navigation for the editor views.
//
// Windows folds the pad's two-finger gestures into wheel messages unless the
// window asks for the raw frames, so this source marks the editor windows as
// touchpad capable, consumes the pad's own pointer messages, and hands the
// measured pan and zoom to the views as the wheel and native gesture events
// their controllers already handle. Single contact motion on the pad stays
// untouched: it is the cursor, and the platform keeps delivering it as mouse
// input.
//
// The other platforms deliver a pad's contacts or its pinch themselves, so
// there is nothing to translate there.
namespace EditorTouchpadPointerSource {

    // Registration follows the canvas between the main and detached windows.
    void addSurface(QQuickItem *surface);
    // Deliver through the Quick window so nested controls can route the wheel.
    void addScrollArea(QQuickItem *viewport);

    // The device every synthesized event is stamped with. A controller that sees
    // this identity is handling a gesture from this source rather than a real
    // platform device.
    const QPointingDevice *deviceIdentity();

    // Axis the stroke in flight has settled on, empty until the contacts have
    // moved enough to tell the axes apart. A pad pinch can scale one axis or both,
    // and the platform reports the scale without saying which: the geometry of the
    // two contacts is the only thing that answers it.
    Qt::Orientations currentZoomAxes();

} // namespace EditorTouchpadPointerSource

#endif // EDITORTOUCHPADPOINTERSOURCE_H
