pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.AbstractButton {
    id: button
    property string label
    property string symbol
    property url artwork
    property bool closeControl: false
    property point windowOrigin: Qt.point(0, 0)
    readonly property color ink: Theme.controlForegroundDefault
    readonly property color hoverFill: closeControl ? Theme.windowCloseButtonHover : Theme.controlFillHover
    readonly property color pressedFill: closeControl ? Theme.windowCloseButtonPressed : Theme.controlFillPressed
    property color glyphSurface: "transparent"
    property int enterDuration: 100
    property int leaveDuration: 300
    readonly property bool engaged: hovered || down
    property real fillOpacity: engaged ? 1 : 0
    readonly property color fill: down ? pressedFill : hoverFill
    readonly property color visibleFill: Qt.rgba(fill.r, fill.g, fill.b, fill.a * fillOpacity)
    signal activated(bool checked)
    Accessible.name: label
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    padding: 0
    onClicked: activated(checked)
    Behavior on fillOpacity {
        NumberAnimation { duration: button.engaged ? button.enterDuration : button.leaveDuration; easing.type: Easing.OutCubic }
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
            source: button.artwork
        }
    }
}
