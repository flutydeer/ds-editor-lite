import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui/Viewport.js" as Viewport

Item {
    id: panel
    anchors.fill: parent
    clip: true
    required property QtObject controller
    readonly property real frameWidth: Viewport.aligned(1, Screen.devicePixelRatio)
    Component.onCompleted: controller.attachPanes(header, page)

    Item {
        id: header
        x: panel.frameWidth
        width: Math.max(0, panel.width - 2 * x)
        height: Math.min(panel.height, Viewport.aligned(panel.controller.headerHeight, Screen.devicePixelRatio))
    }
    PixelAlignedRect {
        edge: Qt.BottomEdge
        anchors { bottom: header.bottom; left: header.left; right: header.right }
        height: 1
        color: Theme.borderSubtle
    }
    Item {
        id: page
        // Keep the time axis independent of the stroke width. Round the total
        // vertical inset once so both toolbars land on physical pixels.
        x: 1
        y: header.height
        width: Math.max(0, panel.width - 2 * x)
        height: Math.max(0, panel.height - Viewport.aligned(panel.controller.headerHeight + 1,
                                                          Screen.devicePixelRatio))
        clip: true
    }
}
