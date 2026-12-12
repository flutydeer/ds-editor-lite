pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import QtQuick.Controls.Basic as Basic

Basic.AbstractButton {
    id: button
    readonly property string label: closeControl ? qsTr("Close")
        : !checkable ? qsTr("Minimize") : checked ? qsTr("Restore") : qsTr("Maximize")
    readonly property string symbol: Qt.platform.os !== "windows" ? ""
        : closeControl ? "\ue8bb" : !checkable ? "\ue921" : checked ? "\ue923" : "\ue922"
    readonly property string iconName: closeControl ? "close"
        : !checkable ? "minimize" : checked ? "restore" : "maximize"
    font: ScreenControlStyle.windowSymbolFont
    property bool closeControl: false
    property point windowOrigin: Qt.point(0, 0)
    readonly property color ink: Theme.controlForegroundDefault
    readonly property color hoverFill: closeControl ? Theme.windowCloseButtonHover : Theme.controlFillHover
    readonly property color pressedFill: closeControl ? Theme.windowCloseButtonPressed : Theme.controlFillPressed
    property color glyphSurface: "transparent"
    property real motionScale: 1
    readonly property bool engaged: hovered || down
    property real fillOpacity: engaged ? 1 : 0
    readonly property color fill: down ? pressedFill : hoverFill
    readonly property color visibleFill: Qt.rgba(fill.r, fill.g, fill.b, fill.a * fillOpacity)
    Accessible.name: label
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: 0
    Behavior on fillOpacity {
        NumberAnimation { duration: Math.trunc((button.engaged ? 100 : 300) * button.motionScale); easing.type: Easing.OutCubic }
    }
    background: Rectangle { color: button.fill; opacity: button.fillOpacity }
    contentItem: Item {
        ScreenLabel {
            anchors.fill: parent
            visible: button.symbol.length > 0
            text: button.symbol
            font: button.font
            color: !button.enabled ? Theme.controlForegroundDisabled
                   : button.closeControl && button.engaged ? Theme.windowCloseButtonForeground
                   : button.down ? Theme.controlForegroundPressed : button.ink
            horizontalAlignment: Qt.AlignHCenter
            originRoot: button
            rootOrigin: button.windowOrigin
            layeredBackground: button.glyphSurface.a > 0
            backgroundColor: button.glyphSurface.a > 0
                             ? Qt.tint(button.glyphSurface, button.visibleFill) : button.visibleFill
        }
        PixelAlignedImage {
            visible: !button.symbol.length
            anchors.centerIn: parent
            width: 14
            height: 14
            source: visible ? ScreenControlStyle.windowIcon(button.iconName,
                button.enabled ? Theme.iconPrimary : Theme.iconDisabled, Screen.devicePixelRatio) : ""
        }
    }
}
