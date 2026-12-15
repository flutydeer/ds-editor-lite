pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.ToolTip {
    id: tip
    required property point pointerPosition
    font: ControlStyle.controlFont
    popupType: Basic.Popup.Window
    width: Math.min(implicitWidth, Screen.width)
    readonly property bool windowsInsets: Qt.platform.os === "windows"
    readonly property int baseTimeoutMs: 10000
    readonly property int extraMsPerCharacter: 40
    delay: ScreenToolTipMetrics.wakeDelayMs()
    timeout: baseTimeoutMs + Math.max(0, text.length - 100) * extraMsPerCharacter
    horizontalPadding: 12
    leftPadding: windowsInsets ? 11 : horizontalPadding
    verticalPadding: windowsInsets ? 5 : 9

    onAboutToShow: {
        const pos = ScreenToolTipMetrics.position(parent, pointerPosition, implicitHeight)
        x = pos.x
        y = pos.y
    }
    contentItem: ThemedLabel {
        text: tip.text
        font: tip.font
        verticalAlignment: Qt.AlignTop
        wrapMode: tip.width < tip.implicitWidth ? Text.WordWrap : Text.NoWrap
        color: Theme.tooltipText
    }
    background: Rectangle {
        color: Theme.tooltipBackground
        ControlSurface {
            anchors.fill: parent
            fill: "transparent"
            stroke: Theme.tooltipBorder
            radius: 0
        }
    }
}
