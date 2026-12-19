pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "Viewport.js" as Viewport

Item {
    id: header
    anchors.fill: parent
    required property QtObject panel
    Component.onCompleted: panel.attachToolbarPane(toolbar)
    readonly property real spacing: Viewport.aligned(UiMetrics.controlSpacing, Screen.devicePixelRatio)
    readonly property real actionsWidth: panel.detached ? 0 : actions.implicitWidth
    readonly property int controlsWidth: 5 + segments.implicitWidth + 24 + actionsWidth + 8
    readonly property real toolbarSpace: Math.max(0, width - controlsWidth)
    readonly property int minimumHeaderWidth: controlsWidth + panel.toolbarMinimum.width
    onMinimumHeaderWidthChanged: panel.updateMinimumWidth(minimumHeaderWidth)
    implicitWidth: controlsWidth + panel.toolbarHint.width
    implicitHeight: 13 + Math.max(segments.implicitHeight, panel.toolbarHint.height)

    Connections {
        target: header.panel
        function onCurrentChanged(index: int) { segments.currentIndex = index }
    }
    SegmentedTabs {
        id: segments
        tabs: header.panel.tabs
        controlFont: ControlStyle.controlFont
        onCurrentIndexChanged: header.panel.setCurrentIndex(currentIndex)
        x: 5
        y: header.spacing
        width: implicitWidth
        implicitHeight: UiMetrics.controlHeight
        height: Math.max(0, header.height - 2 * y)
    }
    Item {
        id: toolbar
        x: segments.x + segments.width + 24
        y: segments.y
        width: Math.min(header.panel.toolbarHint.width, header.toolbarSpace)
        height: Math.max(0, header.height - 13)
    }

    component PanelButton: ToolbarIconButton {
        id: button
        onHoveredChanged: header.panel.showHint(hovered ? text : "", button)
        onPressed: header.panel.showHint("", null)
    }
    Row {
        id: actions
        x: header.width - header.actionsWidth - 8
        y: segments.y
        spacing: header.spacing
        visible: !header.panel.detached
        PanelButton {
            objectName: "btnPanelDetach"
            text: qsTranslate("TabPanelTitleBar", "Detach to window")
            glyph: "panel_separate_window_20_regular"
            visible: header.panel.allowDetach
            onClicked: header.panel.requestDetach()
        }
        PanelButton {
            objectName: "btnPanelMaximize"
            text: qsTranslate("TabPanelTitleBar", "Maximize or restore")
            glyph: "panel_maximize_24_filled"
            checked: header.panel.maximized
            onClicked: header.panel.toggleMaximized()
        }
        PanelButton {
            objectName: "btnPanelHide"
            text: qsTranslate("TabPanelTitleBar", "Hide")
            glyph: "panel_hide_24_filled"
            onClicked: header.panel.hidePanel()
        }
    }
}
