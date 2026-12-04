pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Basic.Button {
    id: button
    readonly property bool settingsTabStop: true
    required property Item form
    implicitHeight: 28
    implicitWidth: Math.max(50, label.implicitWidth + 26)
    padding: 0
    hoverEnabled: true
    font: form.panel.controlFont
    readonly property color surface: flat && (!enabled || (!down && !hovered))
        ? "transparent"
        : form.colors[!enabled ? "control.fill.disabled" :
                      down ? "control.fill.pressed" :
                      hovered ? (flat ? "accent.subtle" : "control.fill.hover") : "control.fill.default"]
    background: Controls.ScreenControlShape {
        radius: 4
        fill: button.surface
        stroke: button.visualFocus ? button.form.colors["control.border.focus"]
                                    : button.flat ? "transparent" : button.form.colors["control.border.default"]
        originRoot: button.form
        rootOrigin: button.form.screenOrigin
    }
    contentItem: Controls.ScreenLabel {
        id: label
        text: button.text.replace(/&([^&])/g, "$1")
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        color: button.form.colors[button.enabled ? "control.foreground.default" : "control.foreground.disabled"]
        backgroundColor: Qt.tint(button.form.colors["surface.panel"], button.surface)
        originRoot: button.form
        rootOrigin: button.form.screenOrigin
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
}
