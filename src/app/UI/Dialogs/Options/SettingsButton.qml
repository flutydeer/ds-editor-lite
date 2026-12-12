pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Controls

Basic.Button {
    id: button
    DialogFocus.tabStop: true
    required property Item form
    property bool outlined: true
    implicitHeight: 28
    implicitWidth: Math.max(50, label.implicitWidth + (outlined ? 26 : 24))
    padding: 0
    hoverEnabled: true
    font: form.panel.controlFont
    readonly property color fill: flat && (!enabled || (!down && !hovered))
        ? "transparent"
        : (!enabled ? Theme.controlFillDisabled :
                      down ? Theme.controlFillPressed :
                      hovered ? (flat ? Theme.accentSubtle : Theme.controlFillHover) : Theme.controlFillDefault)
    // Combine the two translucent layers of the filled button in one shape.
    readonly property color surface: outlined || flat ? fill : Qt.tint(fill, fill)
    background: Controls.ScreenControlShape {
        radius: 4
        fill: button.surface
        stroke: button.visualFocus ? Theme.controlBorderFocus
              : button.outlined && !button.flat ? Theme.controlBorderDefault
              : "transparent"
        originRoot: button.form
        rootOrigin: button.form.screenOrigin
    }
    contentItem: Controls.ScreenLabel {
        id: label
        text: button.text.replace(/&([^&])/g, "$1")
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        color: !button.enabled ? Theme.controlForegroundDisabled
                                  : button.down ? Theme.controlForegroundPressed : Theme.controlForegroundDefault
        backgroundColor: Qt.tint(Theme.surfacePanel, button.surface)
        originRoot: button.form
        rootOrigin: button.form.screenOrigin
    }
    onActiveFocusChanged: if (activeFocus) form.revealControl(button)
}
