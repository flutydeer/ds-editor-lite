pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Controls

Item {
    id: form
    required property QtObject controller
    readonly property font controlFont: ScreenControlStyle.controlFont
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    readonly property int minimumListWidth: 280
    readonly property int maximumListWidth: Math.max(minimumListWidth, width - details.minimumWidth)
    property int requestedListWidth: minimumListWidth
    readonly property int listWidth: Math.min(requestedListWidth, maximumListWidth)

    PackageListPane {
        id: list
        objectName: "packageListPane"
        anchors.left: parent.left
        height: parent.height
        width: form.listWidth
        controller: form.controller
        controlFont: form.controlFont
        rootOrigin: form.rootOrigin
    }
    PackageDetailsPane {
        id: details
        anchors.left: list.right
        anchors.right: parent.right
        height: parent.height
        controller: form.controller
        controlFont: form.controlFont
        originRoot: form
        rootOrigin: form.rootOrigin
    }

    Item {
        objectName: "packagePaneGrip"
        x: list.width - width / 2
        width: 8
        height: parent.height
        HoverHandler { id: hover; cursorShape: Qt.SplitHCursor }
        DragHandler {
            id: drag
            property int startWidth
            target: null
            cursorShape: Qt.SplitHCursor
            yAxis.enabled: false
            dragThreshold: 0
            function resizeBy(offset) {
                const next = Math.round(startWidth + offset)
                form.requestedListWidth = Math.max(form.minimumListWidth,
                                                  Math.min(form.maximumListWidth, next))
            }
            onActiveChanged: {
                if (active) {
                    startWidth = form.listWidth
                    // DragHandler publishes its translation on subsequent moves.
                    resizeBy(centroid.scenePosition.x - centroid.scenePressPosition.x)
                }
            }
            onActiveTranslationChanged: {
                if (active)
                    resizeBy(activeTranslation.x)
            }
        }
        SplitterHighlight {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 2
            height: parent.height
            highlighted: drag.active || hover.hovered
        }
    }
}
