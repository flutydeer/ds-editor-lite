pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: header
    anchors.fill: parent
    required property QtObject panel
    readonly property point windowOrigin: Geometry.sceneOrigin(header)
    Component.onCompleted: panel.attachToolbarPane(toolbar)
    readonly property int actionsWidth: panel.detached ? 0 : panel.allowDetach ? 96 : 62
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
        controlFont: ScreenControlStyle.controlFont
        onCurrentIndexChanged: header.panel.setCurrentIndex(currentIndex)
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
        width: Math.min(header.panel.toolbarHint.width, header.toolbarSpace)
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
                readonly property color tint: !button.enabled ? Theme.iconDisabled
                                              : button.checked ? Theme.accentDefault : Theme.iconPrimary
                width: 16
                height: 16
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                source: Icons.source(button.glyph, tint, Screen.devicePixelRatio)
            }
        }
        background: ScreenControlShape {
            originRoot: header
            rootOrigin: header.windowOrigin
            radius: 6
            fill: button.down ? Theme.controlFillPressed
                : button.checked ? (button.hovered ? Theme.selectionHoverFill : Theme.selectionFill)
                : button.hovered ? Theme.controlFillHover : "transparent"
        }
        onHoveredChanged: header.panel.showHint(hovered ? text : "", button)
        onPressed: header.panel.showHint("", null)
    }
    Row {
        id: actions
        x: Geometry.anchoredExtent(header.windowOrigin.x, header.width, Screen.devicePixelRatio)
           - header.actionsWidth - 8
        y: Math.floor((header.height - 28) / 2)
        spacing: 6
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
