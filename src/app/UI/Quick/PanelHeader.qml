pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: header
    required property var tabs
    required property font controlFont
    property point sceneOffset
    readonly property point windowOrigin: Geometry.screenOrigin(header, null, sceneOffset)
    property bool detached: false
    property bool allowDetach: true
    property bool maximized: false
    property string detachLabel
    property string maximizeLabel
    property string hideLabel
    property color iconColor: palette.buttonText
    property color disabledIconColor: palette.mid
    property color checkedIconColor: palette.highlight
    property color disabledCheckedIconColor: palette.mid
    property color hoverFill: palette.midlight
    property color pressedFill: palette.mid
    property color checkedFill: palette.highlight
    property color checkedHoverFill: palette.highlight
    property size toolbarHint: Qt.size(0, 0)
    property size toolbarMinimum: Qt.size(0, 0)
    readonly property alias tabStrip: segments
    readonly property alias toolbarPane: toolbar
    readonly property int actionsWidth: detached ? 0 : allowDetach ? 96 : 62
    readonly property int controlsWidth: 5 + segments.implicitWidth + 24 + actionsWidth + 8
    readonly property int minimumHeaderWidth: controlsWidth + toolbarMinimum.width
    implicitWidth: controlsWidth + toolbarHint.width
    implicitHeight: 13 + Math.max(segments.implicitHeight, toolbarHint.height)
    signal detachRequested()
    signal maximizeRequested()
    signal hideRequested()
    signal hintRequested(string label)

    SegmentedTabs {
        id: segments
        tabs: header.tabs
        controlFont: header.controlFont
        x: 5
        y: 6
        width: implicitWidth
        implicitHeight: 28
        height: Math.max(0, header.height - 13)
        windowOrigin: Qt.point(header.windowOrigin.x + x, header.windowOrigin.y + y)
    }
    Item {
        id: toolbar
        x: segments.x + segments.width + 24
        y: segments.y
        width: Math.max(0, Math.min(header.toolbarHint.width,
                                    header.width - x - header.actionsWidth - 8))
        height: segments.height
    }

    component PanelButton: Basic.Button {
        id: button
        required property string glyph
        width: 28
        height: 28
        padding: 0
        hoverEnabled: true
        Accessible.name: text
        contentItem: Item {
            Image {
                readonly property point origin: Qt.point(header.windowOrigin.x + actions.x + button.x,
                                                         header.windowOrigin.y + actions.y + button.y)
                readonly property real scaleFactor: Screen.devicePixelRatio
                readonly property color tint: button.checked
                    ? (button.enabled ? header.checkedIconColor : header.disabledCheckedIconColor)
                    : (button.enabled ? header.iconColor : header.disabledIconColor)
                width: 16
                height: 16
                x: Math.round((origin.x + (parent.width - width) / 2) * scaleFactor)
                   / scaleFactor - origin.x
                y: Math.round((origin.y + (parent.height - height) / 2) * scaleFactor)
                   / scaleFactor - origin.y
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + tint.toString().slice(1) + "/" + scaleFactor
                smooth: false
            }
        }
        background: ScreenControlShape {
            originRoot: header
            rootOrigin: header.windowOrigin
            radius: 6
            fill: button.down ? header.pressedFill
                : button.checked ? (button.hovered ? header.checkedHoverFill : header.checkedFill)
                : button.hovered ? header.hoverFill : "transparent"
        }
        onHoveredChanged: header.hintRequested(hovered ? text : "")
        onPressed: header.hintRequested("")
    }
    Row {
        id: actions
        x: header.width - header.actionsWidth - 8
        y: Math.floor((header.height - 28) / 2)
        spacing: 6
        visible: !header.detached
        PanelButton {
            objectName: "btnPanelDetach"
            text: header.detachLabel
            glyph: "panel_separate_window_20_regular"
            visible: header.allowDetach
            onClicked: header.detachRequested()
        }
        PanelButton {
            objectName: "btnPanelMaximize"
            text: header.maximizeLabel
            glyph: "panel_maximize_24_filled"
            checked: header.maximized
            onClicked: header.maximizeRequested()
        }
        PanelButton {
            objectName: "btnPanelHide"
            text: header.hideLabel
            glyph: "panel_hide_24_filled"
            onClicked: header.hideRequested()
        }
    }
}
