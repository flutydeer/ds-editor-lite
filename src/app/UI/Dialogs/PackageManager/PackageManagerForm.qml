pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: form
    required property QtObject controller
    required property font controlFont
    property point rootOrigin
    readonly property var colors: controller.packageColors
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
            onActiveChanged: if (active) startWidth = form.listWidth
            onActiveTranslationChanged: {
                if (active) {
                    const next = Math.round(startWidth + activeTranslation.x)
                    form.requestedListWidth = Math.max(form.minimumListWidth,
                                                      Math.min(form.maximumListWidth, next))
                }
            }
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 2
            height: parent.height
            color: form.colors["accent.subtle"]
            visible: drag.active || hover.hovered
        }
    }
}
