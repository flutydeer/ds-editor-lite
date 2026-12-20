pragma ComponentBehavior: Bound
import QtQuick

TapHandler {
    id: tap
    required property Item view
    signal activated(int modifiers, point position)

    function activate(modifiers: int, position: point) {
        view.forceActiveFocus(Qt.MouseFocusReason)
        activated(modifiers, position)
    }

    onTapped: eventPoint => activate(tap.point.modifiers, eventPoint.position)
}
