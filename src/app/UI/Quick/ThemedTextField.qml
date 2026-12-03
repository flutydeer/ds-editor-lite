pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TextField {
    id: field
    required property var colors
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    implicitHeight: 28
    leftPadding: 11
    rightPadding: 9
    topPadding: 0
    bottomPadding: 0
    selectByMouse: true
    renderType: Text.NativeRendering
    color: colors["control.foreground.default"]
    placeholderTextColor: Qt.rgba(color.r, color.g, color.b, color.a / 2)
    selectionColor: colors["selection.textFill"]
    selectedTextColor: colors["selection.text"]
    background: ScreenControlShape {
        radius: 4
        originRoot: field.originRoot
        rootOrigin: field.rootOrigin
        fill: field.colors[field.activeFocus ? "surface.input" : "control.fill.default"]
        stroke: field.colors["control.border.default"]
        bottomStroke: field.colors[field.activeFocus ? "control.border.focus" : "border.strong"]
    }
}
