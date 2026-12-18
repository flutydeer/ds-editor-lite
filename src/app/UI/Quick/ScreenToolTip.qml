pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.ToolTip {
    id: tip
    required property point pointerPosition
    property int textFormat: Text.PlainText
    font: ControlStyle.controlFont
    popupType: Basic.Popup.Window
    implicitWidth: Math.min(Math.ceil(implicitContentWidth) + leftPadding + rightPadding,
                            Screen.desktopAvailableWidth,
                            textFormat === Text.RichText ? Math.ceil(metrics.averageCharacterWidth * 80) : Infinity)
    FontMetrics { id: metrics; font: tip.font }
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
        textFormat: tip.textFormat
        font: tip.font
        verticalAlignment: Qt.AlignTop
        wrapMode: Text.Wrap
        color: Theme.tooltipText
    }
    background: Rectangle {
        readonly property bool graphicsShared: PopupWindowStyle.adoptGraphics(
            Window.window, Window.window ? Window.window.transientParent : null)
        color: Theme.tooltipBackground
        ControlSurface {
            anchors.fill: parent
            fill: "transparent"
            stroke: Theme.tooltipBorder
            radius: 0
        }
    }
}
