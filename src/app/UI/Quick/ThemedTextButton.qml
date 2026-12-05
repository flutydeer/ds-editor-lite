pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property var colors
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: colors["surface.panel"]
    property color underlay: "transparent"
    property int minimumLabelWidth: 0
    property bool outlined: true
    property bool clipLabel: false
    property bool accented: highlighted
    readonly property string displayLabel: text.replace(/&&|&/g, mark => mark === "&&" ? "&" : "")
    Accessible.name: displayLabel
    readonly property color fill: accented
        ? colors[!enabled ? "control.fill.checkedDisabled" : down ? "accent.pressed"
                 : hovered ? "accent.hover" : "accent.default"]
        : colors[!enabled ? "control.fill.disabled" : down ? "control.fill.pressed"
                 : hovered ? "control.fill.hover" : "control.fill.default"]
    implicitHeight: 28
    implicitWidth: Math.max(minimumLabelWidth, label.implicitWidth + 26)
    hoverEnabled: true
    padding: 0
    contentItem: ScreenLabel {
        id: label
        text: button.text
        mnemonicFlags: platformMnemonicFlags
        font: button.font
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        horizontalAlignment: Qt.AlignHCenter
        clipGlyphs: button.clipLabel
        elide: button.clipLabel ? Qt.ElideNone : Qt.ElideRight
        backgroundColor: Qt.tint(Qt.tint(button.underlyingColor, button.underlay), button.fill)
        color: button.accented
            ? button.colors[!button.enabled ? "control.foreground.checkedDisabled"
                            : button.down ? "control.foreground.checkedPressed" : "text.onAccent"]
            : button.colors[!button.enabled ? "control.foreground.disabled"
                            : button.down ? "control.foreground.pressed" : "control.foreground.default"]
    }
    background: ScreenControlShape {
        radius: 4
        fill: button.fill
        underlay: button.underlay
        stroke: button.visualFocus ? button.colors["accent.default"]
                : button.outlined ? button.colors["control.border.default"] : "transparent"
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
    }
}
