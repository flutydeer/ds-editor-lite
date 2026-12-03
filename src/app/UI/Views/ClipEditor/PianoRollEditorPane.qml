pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: pane
    anchors.fill: parent
    required property int pianoMinimumHeight
    required property int parameterMinimumHeight
    property color backgroundColor
    property color dividerColor
    property bool showPiano: true
    property bool showParameters: true
    property real parameterExtent: -1
    readonly property real parameterMinimum: Math.min(parameterMinimumHeight, height / 2)
    readonly property real parameterMaximum: height - Math.min(pianoMinimumHeight, height / 2)
    readonly property real parameterHeight: !showParameters ? 0 : !showPiano ? height
        : Math.round(Math.max(parameterMinimum,
                              Math.min(parameterMaximum, parameterExtent < 0
                                       ? height / 3 : parameterExtent)))
    readonly property alias pianoSlot: piano
    readonly property alias parameterSlot: parameters

    Rectangle {
        anchors.fill: parent
        color: pane.backgroundColor
        bottomLeftRadius: 6
        bottomRightRadius: 6
    }
    Item {
        id: piano
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.max(0, pane.height - pane.parameterHeight)
        visible: pane.showPiano
    }
    Item {
        id: parameters
        anchors { top: piano.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
        visible: pane.showParameters
    }
    Item {
        id: grip
        objectName: "pianoParameterDivider"
        width: parent.width
        height: 8
        y: Math.max(0, Math.min(pane.height - height, piano.height - height / 2))
        z: 10
        visible: pane.height >= height

        HoverHandler {
            id: hover
            cursorShape: Qt.SplitVCursor
        }
        TapHandler {
            gesturePolicy: TapHandler.WithinBounds
        }
        DragHandler {
            id: drag
            target: null
            dragThreshold: 0
            cursorShape: Qt.SplitVCursor
            xAxis.enabled: false
            property real startHeight
            function resizeBy(offset) {
                const requested = Math.round(startHeight - offset)
                const collapse = pane.parameterMinimumHeight / 2
                pane.showPiano = true
                pane.showParameters = requested >= collapse + (pane.showParameters ? 0 : 20)
                if (pane.showParameters)
                    pane.parameterExtent = Math.max(pane.parameterMinimum,
                                                    Math.min(pane.parameterMaximum, requested))
            }
            onActiveChanged: {
                if (active) {
                    startHeight = pane.parameterHeight
                    resizeBy(centroid.scenePosition.y - centroid.scenePressPosition.y)
                }
            }
            onActiveTranslationChanged: {
                if (active)
                    resizeBy(activeTranslation.y)
            }
        }
        Rectangle {
            width: parent.width
            height: 2
            anchors.verticalCenter: parent.verticalCenter
            color: pane.dividerColor
            visible: hover.hovered || drag.active
        }
    }
}
