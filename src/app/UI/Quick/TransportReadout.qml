pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import DsEditor.Controls
import DsEditor.Theme

FocusScope {
    id: readout
    required property QtObject controller
    required property font labelFont
    required property font inputFont
    required property string caption
    readonly property alias text: label.text
    property bool leadingCap: false
    property bool trailingCap: false
    readonly property bool editing: controller.editing
    readonly property bool extended: !editing && (hover.hovered || controller.popupOpen)
    readonly property bool overArrow: hover.hovered && hover.point.position.y >= height
    readonly property color fill: Theme.surfaceRaised
    implicitWidth: Math.ceil(label.implicitWidth) + 24
    implicitHeight: UiMetrics.controlHeight
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: caption
    Accessible.description: controller.text
    Accessible.onPressAction: controller.press(popupAnchor, true)

    function edit() {
        controller.beginEditing(readout, inputFont, caption, leadingCap, trailingCap)
    }
    Keys.onReturnPressed: edit()
    Keys.onEnterPressed: edit()
    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_F2) {
            edit()
            event.accepted = true
        } else if (event.key === Qt.Key_Down && event.modifiers & Qt.AltModifier) {
            controller.press(popupAnchor, true)
            event.accepted = true
        }
    }
    ControlSurface {
        anchors.fill: parent
        fill: readout.fill
        radius: readout.leadingCap ? 4 : 0
        bottomLeftRadius: readout.extended ? 0 : radius
        topRightRadius: readout.trailingCap ? 4 : 0
        bottomRightRadius: readout.extended ? 0 : topRightRadius
        focusColor: readout.activeFocus && !readout.editing && Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
                    ? Theme.accentDefault : "transparent"
    }
    ThemedLabel {
        id: label
        anchors.centerIn: parent
        anchors.alignWhenCentered: false
        elide: Text.ElideNone
        text: readout.controller.text
        visible: !readout.editing
        font: readout.labelFont
        color: Theme.textPrimary
    }
    // Keep the popup below the tab even when opened without hovering first.
    Item {
        id: popupAnchor
        width: readout.width
        height: readout.height + expand.height
        containmentMask: pointerArea

        Item {
            id: pointerArea
            width: parent.width
            height: readout.extended ? parent.height : readout.height
            HoverHandler {
                id: hover
                enabled: !readout.editing
                blocking: true
                cursorShape: readout.overArrow ? Qt.PointingHandCursor : Qt.ArrowCursor
            }
        }

        ControlSurface {
            id: expand
            objectName: "transportExpand"
            visible: readout.extended
            y: readout.height
            width: readout.width
            height: 18
            radius: 4
            topLeftRadius: 0
            topRightRadius: 0
            underlay: readout.fill
            fill: expandTap.pressed ? Theme.controlFillPressed
                : readout.overArrow ? Theme.controlFillHover : "transparent"
            PixelAlignedRect {
                edge: Qt.TopEdge
                width: parent.width
                height: 1
                color: Theme.borderSubtle
            }
            Shape {
                anchors.centerIn: parent
                width: 10
                height: 5
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeWidth: -1
                    fillColor: Theme.iconPrimary
                    startX: 0
                    startY: 0
                    PathLine { x: 10; y: 0 }
                    PathLine { x: 5; y: 5 }
                    PathLine { x: 0; y: 0 }
                }
            }
            TapHandler {
                id: expandTap
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                gesturePolicy: TapHandler.WithinBounds
                onTapped: readout.controller.press(popupAnchor, true)
            }
        }
    }
    TapHandler {
        enabled: !readout.editing
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        gesturePolicy: TapHandler.WithinBounds
        onPressedChanged: {
            if (!pressed)
                return
            if (point.pressedButtons & Qt.RightButton)
                readout.controller.press(popupAnchor, true)
            // Touch and pen input may have no hover phase to expose the tab.
            else if (point.device.type === PointerDevice.TouchScreen
                     || point.device.type === PointerDevice.Stylus)
                readout.controller.press(popupAnchor, false)
        }
        onDoubleTapped: (point, button) => {
            if (button !== Qt.RightButton) readout.edit()
        }
    }
}
