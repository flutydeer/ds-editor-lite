pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

FocusScope {
    id: readout
    required property QtObject controller
    required property font labelFont
    required property font inputFont
    required property string caption
    required property bool popupOpen
    readonly property alias text: label.text
    property bool leadingCap: false
    property bool trailingCap: false
    readonly property bool editing: controller.editing
    readonly property bool extended: !editing && !popupOpen && hover.hovered
    readonly property bool overArrow: extended && hover.point.position.y >= height
    readonly property color fill: Theme.surfaceRaised
    implicitWidth: Math.ceil(label.implicitWidth) + 24
    implicitHeight: UiMetrics.controlHeight
    activeFocusOnTab: true
    Accessible.role: Accessible.ComboBox
    Accessible.name: caption
    Accessible.description: controller.text
    Accessible.onPressAction: controller.press(readout, true)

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
            controller.press(readout, true)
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
    // Only the hover area grows. The readout itself remains the popup anchor.
    Item {
        width: readout.width
        height: readout.height + (readout.extended ? expand.height : 0)
        HoverHandler {
            id: hover
            enabled: !readout.editing
            blocking: true
            cursorShape: readout.overArrow ? Qt.PointingHandCursor : Qt.ArrowCursor
        }

        ControlSurface {
            id: expand
            objectName: "transportExpand"
            visible: readout.extended
            y: readout.height
            width: readout.width
            height: 20
            radius: 4
            topLeftRadius: 0
            topRightRadius: 0
            underlay: readout.fill
            fill: expandTap.pressed ? Theme.controlFillPressed
                : readout.overArrow ? Theme.controlFillHover : "transparent"
            stroke: Theme.light ? Theme.transportExpandBorder : "transparent"
            // Dark separates the strip with its top edge only.
            PixelAlignedRect {
                edge: Qt.TopEdge
                visible: !Theme.light
                width: parent.width
                height: 1
                color: Theme.transportExpandBorder
            }
            EditorIcon {
                anchors.fill: parent
                glyph: "chevron_down_16_regular"
            }
            TapHandler {
                id: expandTap
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                gesturePolicy: TapHandler.WithinBounds
                onTapped: readout.controller.press(readout, true)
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
                readout.controller.press(readout, true)
            // Touch and pen input may have no hover phase to expose the tab.
            else if (point.device.type === PointerDevice.TouchScreen
                     || point.device.type === PointerDevice.Stylus)
                readout.controller.press(readout, false)
        }
        onDoubleTapped: (point, button) => {
            if (button !== Qt.RightButton) readout.edit()
        }
    }
}
