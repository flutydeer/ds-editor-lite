import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property var colors
    required property Item originRoot
    required property point rootOrigin
    required property color underlyingColor
    readonly property color fill: flat ? "transparent" : checked
        ? colors[down ? "control.fill.checkedPressed" : hovered ? "control.fill.checkedHover" : "control.fill.checked"]
        : colors[down ? "control.fill.pressed" : hovered ? "control.fill.hover" : "control.fill.default"]
    readonly property color underlay: flat ? "transparent" : colors[hovered ? "control.fill.hover" : "control.fill.default"]
    height: 28
    implicitWidth: Math.ceil(implicitContentWidth) + (flat ? 0 : 24)
    padding: 0
    hoverEnabled: true
    contentItem: ScreenLabel {
        text: button.text
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        backgroundColor: Qt.tint(Qt.tint(button.underlyingColor, button.underlay), button.fill)
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        color: button.down ? button.colors[button.checked ? "control.foreground.checkedPressed"
                                                         : "control.foreground.pressed"]
                           : button.colors[button.checked ? "control.foreground.checked"
                                                          : "control.foreground.default"]
    }
    background: ScreenControlShape {
        fill: button.fill
        underlay: button.underlay
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        focusColor: button.visualFocus ? button.colors["accent.default"] : "transparent"
    }
}
