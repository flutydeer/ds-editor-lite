import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property var colors
    height: 28
    implicitWidth: Math.ceil(implicitContentWidth) + (flat ? 0 : 24)
    padding: 0
    hoverEnabled: true
    contentItem: Text {
        text: button.text
        font: button.font
        topPadding: 2
        renderType: Text.NativeRendering
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        color: button.down ? button.colors[button.checked ? "control.foreground.checkedPressed"
                                                         : "control.foreground.pressed"]
                           : button.colors[button.checked ? "control.foreground.checked"
                                                          : "control.foreground.default"]
    }
    background: Rectangle {
        radius: 4
        color: button.flat ? "transparent" : button.checked
               ? button.colors[button.down ? "control.fill.checkedPressed" : button.hovered
                               ? "control.fill.checkedHover" : "control.fill.checked"]
               : button.colors[button.down ? "control.fill.pressed" : button.hovered
                               ? "control.fill.hover" : "control.fill.default"]
        border.color: button.visualFocus ? button.colors["accent.default"] : "transparent"
        border.width: 1
    }
}
