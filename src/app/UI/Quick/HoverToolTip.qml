pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Templates as T

HoverHandler {
    id: pointer
    required property string text
    property int textFormat: Text.PlainText
    property bool pressed: false

    enabled: parent && parent.visible && parent.enabled && text.length > 0
    readonly property T.ToolTip toolTip: ScreenToolTip {
        parent: pointer.parent
        pointerPosition: pointer.point.position
        text: pointer.text
        textFormat: pointer.textFormat
        visible: pointer.enabled && pointer.hovered && !pointer.pressed
    }
}
