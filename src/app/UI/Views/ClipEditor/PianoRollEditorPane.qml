pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import "qrc:/ui/Viewport.js" as Viewport

Item {
    id: pane
    anchors.fill: parent
    required property int pianoMinimumHeight
    required property int parameterMinimumHeight
    required property QtObject controller
    readonly property bool showPiano: controller.showPiano
    readonly property bool showParameters: controller.showParameters
    onParentChanged: if (controller) controller.attachRegions(parent ? piano : null,
                                                               parent ? parameters : null)
    property real parameterExtent: parameterMinimumHeight
    readonly property real parameterMinimum: Math.min(parameterMinimumHeight, height / 2)
    readonly property real parameterMaximum: height - Math.min(pianoMinimumHeight, height / 2)
    readonly property real parameterHeight: !showParameters ? 0 : !showPiano ? height
        : Viewport.aligned(Math.max(parameterMinimum, Math.min(parameterMaximum, parameterExtent)),
                           Screen.devicePixelRatio)

    Rectangle {
        anchors.fill: parent
        color: Theme.pianoRollBackground
        bottomLeftRadius: 6
        bottomRightRadius: 6
    }
    Item {
        id: piano
        anchors { top: parent.top; left: parent.left; right: parent.right }
        height: Math.max(0, pane.height - pane.parameterHeight)
        visible: pane.showPiano
        ThemedLabel {
            anchors.fill: parent
            z: 1
            visible: !pane.controller.hasClip
            text: qsTranslate("PianoRollView", "Select a singing clip to edit")
            color: Theme.controlForegroundDisabled
            horizontalAlignment: Text.AlignHCenter
        }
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
                const requested = startHeight - offset
                const collapse = pane.parameterMinimumHeight / 2
                pane.controller.setRegionVisibility(true, requested >= collapse + (pane.showParameters ? 0 : 20))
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
        SplitterHighlight {
            width: parent.width
            height: 2
            anchors.verticalCenter: parent.verticalCenter
            highlighted: hover.hovered || drag.active
        }
    }
}
