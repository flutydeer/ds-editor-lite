import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    readonly property color fill: flat ? "transparent" : checked
        ? (down ? Theme.controlFillCheckedPressed : hovered ? Theme.controlFillCheckedHover : Theme.controlFillChecked)
        : (down ? Theme.controlFillPressed : hovered ? Theme.controlFillHover : Theme.controlFillDefault)
    readonly property color underlay: flat ? "transparent" : (hovered ? Theme.controlFillHover : Theme.controlFillDefault)
    height: UiMetrics.controlHeight
    implicitWidth: Math.ceil(implicitContentWidth) + (flat ? 0 : 24)
    padding: 0
    horizontalPadding: 0
    hoverEnabled: true
    contentItem: ThemedLabel {
        text: button.text
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        color: button.down ? (button.checked ? Theme.controlForegroundCheckedPressed
                                                         : Theme.controlForegroundPressed)
                           : (button.checked ? Theme.controlForegroundChecked
                                                          : Theme.controlForegroundDefault)
    }
    background: ControlSurface {
        fill: button.fill
        underlay: button.underlay
        focusColor: button.visualFocus ? Theme.accentDefault : "transparent"
    }
}
