pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: header
    anchors.fill: parent
    required property var tabs
    required property font controlFont
    readonly property point windowOrigin: Geometry.screenOrigin(header, null, Qt.point(0, 0))
    property bool detached: false
    property bool allowDetach: true
    property bool maximized: false
    property string detachLabel
    property string maximizeLabel
    property string hideLabel
    property color iconColor
    property color disabledIconColor
    property color checkedIconColor
    property color disabledCheckedIconColor
    property color hoverFill
    property color pressedFill
    property color checkedFill
    property color checkedHoverFill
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
    signal hintRequested(string label, Item source)

    SegmentedTabs {
        id: segments
        tabs: header.tabs
        controlFont: header.controlFont
        x: 5
        y: 6
        width: implicitWidth
        implicitHeight: 28
        height: Math.max(0, header.height - 2 * y)
        windowOrigin: Qt.point(header.windowOrigin.x + x, header.windowOrigin.y + y)
    }
    Item {
        id: toolbar
        x: segments.x + segments.width + 24
        y: segments.y
        width: Math.max(0, Math.min(header.toolbarHint.width,
                                    header.width - x - header.actionsWidth - 8))
        height: Math.max(0, header.height - 13)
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
            PixelAlignedImage {
                originRoot: header
                rootOrigin: header.windowOrigin
                readonly property color tint: button.checked
                    ? (button.enabled ? header.checkedIconColor : header.disabledCheckedIconColor)
                    : (button.enabled ? header.iconColor : header.disabledIconColor)
                width: 16
                height: 16
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + tint.toString().slice(1) + "/" + Screen.devicePixelRatio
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
        onHoveredChanged: header.hintRequested(hovered ? text : "", button)
        onPressed: header.hintRequested("", button)
    }
    Row {
        id: actions
        x: Geometry.anchoredExtent(header.windowOrigin.x, header.width, Screen.devicePixelRatio)
           - header.actionsWidth - 8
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
