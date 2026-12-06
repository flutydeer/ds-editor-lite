pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

HoverHandler {
    id: pointer
    required property var colors
    required property string text
    property bool pressed: false

    enabled: parent && parent.visible && parent.enabled && text.length > 0
    readonly property T.ToolTip toolTip: ScreenToolTip {
        parent: pointer.parent
        colors: pointer.colors
        pointerPosition: pointer.point.position
        text: pointer.text
        visible: pointer.enabled && pointer.hovered && !pointer.pressed
    }
}
