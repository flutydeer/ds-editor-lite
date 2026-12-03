pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.AbstractButton {
    id: button
    property string label
    property string symbol
    property url artwork
    property bool closeControl: false
    property bool systemHovered: false
    property point windowOrigin: Qt.point(0, 0)
    property color ink: palette.buttonText
    property color pressedInk: ink
    property color disabledInk: palette.mid
    property color closeInk: ink
    property color hoverFill: palette.button
    property color pressedFill: palette.dark
    property color glyphSurface: "transparent"
    property int enterDuration: 100
    property int leaveDuration: 300
    readonly property bool engaged: systemHovered || hovered || down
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
            color: !button.enabled ? button.disabledInk
                   : button.closeControl && button.engaged ? button.closeInk
                   : button.down ? button.pressedInk : button.ink
            horizontalAlignment: Qt.AlignHCenter
            originRoot: button
            rootOrigin: button.windowOrigin
            screenMaskOnAlpha: true
            translucentSurface: button.glyphSurface.a > 0
            backgroundColor: button.glyphSurface.a > 0
                             ? Qt.tint(button.glyphSurface, button.visibleFill) : button.visibleFill
        }
        Image {
            visible: !button.symbol.length
            anchors.centerIn: parent
            width: 14
            height: 14
            source: button.artwork
            smooth: false
        }
    }
}
