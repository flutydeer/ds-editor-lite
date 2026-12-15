pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.ToolTip {
    id: tip
    required property point pointerPosition
    property var labelStyle: ScreenToolTipMetrics.labelStyle()
    font: labelStyle.font
    popupType: Basic.Popup.Window
    width: Math.min(implicitWidth, Screen.width)
    delay: ScreenToolTipMetrics.wakeDelay()
    timeout: 10000 + Math.max(0, text.length - 100) * 40
    leftPadding: labelStyle.left
    rightPadding: labelStyle.right
    topPadding: labelStyle.top
    bottomPadding: labelStyle.bottom

    function updateWindowMask() { ScreenToolTipMetrics.updateWindowMask(parent, contentItem) }
    onOpened: updateWindowMask()
    onWidthChanged: if (opened) Qt.callLater(updateWindowMask)
    onHeightChanged: if (opened) Qt.callLater(updateWindowMask)
    onAboutToShow: {
        labelStyle = ScreenToolTipMetrics.labelStyle()
        const pos = ScreenToolTipMetrics.position(parent, pointerPosition, implicitHeight)
        x = pos.x
        y = pos.y
    }
    contentItem: ThemedLabel {
        text: tip.text
        font: tip.labelStyle.font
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
