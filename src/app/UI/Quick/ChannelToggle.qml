pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control
    required property bool muteButton
    required property var colors
    required property Item originRoot
    required property point rootOrigin
    required property bool active
    property bool alignToScenePixelCenters: false
    function color(key) { return colors[key] ?? "transparent" }
    required property color rowFill
    width: 24
    height: 24
    padding: 0
    text: muteButton ? "M" : "S"
    hoverEnabled: true
    readonly property string tag: muteButton ? "button.mute." : "button.solo."
    readonly property color ink: active ? control.color(tag + "checked.foreground") : control.color("text.primary")
    readonly property color fill: active
        ? control.color(tag + (down ? "checkedPressed.fill" : hovered ? "checkedHover.fill" : "checked.fill"))
        : control.color(down ? "control.fill.pressed" : hovered ? "control.fill.hover" : "control.fill.default")
    Accessible.checkable: true
    Accessible.checked: active
    Accessible.name: muteButton ? qsTranslate("ChannelView", "Mute") : qsTranslate("ChannelView", "Solo")
    contentItem: ScreenLabel {
        alignToScenePixelCenters: control.alignToScenePixelCenters
        originRoot: control.originRoot
        rootOrigin: control.rootOrigin
        text: control.text
        font: control.font
        color: control.ink
        horizontalAlignment: Qt.AlignHCenter
        backgroundColor: Qt.tint(Qt.tint(control.rowFill, control.color("control.fill.default")), control.fill)
    }
    background: ScreenControlShape {
        originRoot: control.originRoot
        rootOrigin: control.rootOrigin
        fill: control.fill
        underlay: control.color("control.fill.default")
        radius: 4
        focusColor: control.visualFocus && (Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast) ? control.palette.highlight : "transparent"
    }
}
