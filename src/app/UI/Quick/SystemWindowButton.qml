pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import QtQuick.Controls.Basic as Basic

Basic.AbstractButton {
    id: button
    // Finish pointer delivery before the window can hide or destroy its title bar.
    signal invoked(bool checkedState)
    onClicked: Qt.callLater(button.invoked, checked)
    readonly property string label: closeControl ? qsTr("Close")
        : !checkable ? qsTr("Minimize") : checked ? qsTr("Restore") : qsTr("Maximize")
    readonly property string symbol: Qt.platform.os !== "windows" ? ""
        : closeControl ? "\ue8bb" : !checkable ? "\ue921" : checked ? "\ue923" : "\ue922"
    readonly property string iconName: closeControl ? "close"
        : !checkable ? "minimize" : checked ? "restore" : "maximize"
    font: QuickIcons.windowSymbolFont
    property bool closeControl: false
    readonly property color ink: Theme.controlForegroundDefault
    readonly property color hoverFill: closeControl ? Theme.windowCloseButtonHover : Theme.controlFillHover
    readonly property color pressedFill: closeControl ? Theme.windowCloseButtonPressed : Theme.controlFillPressed
    property real motionScale: 1
    readonly property bool engaged: hovered || down
    property real fillOpacity: engaged ? 1 : 0
    readonly property color fill: down ? pressedFill : hoverFill
    Accessible.name: label
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: 0
    Behavior on fillOpacity {
        NumberAnimation { duration: Math.trunc((button.engaged ? 100 : 300) * button.motionScale); easing.type: Easing.OutCubic }
    }
    background: Rectangle { color: button.fill; opacity: button.fillOpacity }
    contentItem: Item {
        ThemedLabel {
            anchors.fill: parent
            visible: button.symbol.length > 0
            text: button.symbol
            font: button.font
            color: !button.enabled ? Theme.controlForegroundDisabled
                   : button.closeControl && button.engaged ? Theme.windowCloseButtonForeground
                   : button.down ? Theme.controlForegroundPressed : button.ink
            horizontalAlignment: Qt.AlignHCenter
        }
        EditorIcon {
            visible: !button.symbol.length
            anchors.centerIn: parent
            side: 14
            source: visible ? QuickIcons.windowIcon(button.iconName,
                button.enabled ? Theme.iconPrimary : Theme.iconDisabled, Screen.devicePixelRatio) : ""
        }
    }
}
