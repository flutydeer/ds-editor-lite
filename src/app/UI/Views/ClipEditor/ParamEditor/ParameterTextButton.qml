import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property Item originRoot
    required property point rootOrigin
    required property color underlyingColor
    readonly property color fill: flat ? "transparent" : checked
        ? (down ? Theme.controlFillCheckedPressed : hovered ? Theme.controlFillCheckedHover : Theme.controlFillChecked)
        : (down ? Theme.controlFillPressed : hovered ? Theme.controlFillHover : Theme.controlFillDefault)
    readonly property color underlay: flat ? "transparent" : (hovered ? Theme.controlFillHover : Theme.controlFillDefault)
    height: 28
    implicitWidth: Math.ceil(implicitContentWidth) + (flat ? 0 : 24)
    padding: 0
    horizontalPadding: 0
    hoverEnabled: true
    contentItem: ScreenLabel {
        text: button.text
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        backgroundColor: Qt.tint(Qt.tint(button.underlyingColor, button.underlay), button.fill)
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        color: button.down ? (button.checked ? Theme.controlForegroundCheckedPressed
                                                         : Theme.controlForegroundPressed)
                           : (button.checked ? Theme.controlForegroundChecked
                                                          : Theme.controlForegroundDefault)
    }
    background: ScreenControlShape {
        fill: button.fill
        underlay: button.underlay
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        focusColor: button.visualFocus ? Theme.accentDefault : "transparent"
    }
}
