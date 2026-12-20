pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: frame
    property var popup: null
    property real fallbackRadius: 8
    property var initialPosition: null
    property int profile: PopupWindowStyle.Standard
    readonly property bool selector: profile === PopupWindowStyle.ParameterSelector
    readonly property real cornerRadius: Math.max(0, fallbackRadius)
    readonly property bool blurActive: frame.visible && frame.Window.window
                                        && frame.Window.window.visible && backdropSource !== null
                                        && PopupWindowStyle.blurAvailable(frame)
    readonly property var backdropSource: {
        // Re-evaluate when the surface enters a window.
        if (!frame.Window.window || !frame.Window.window.visible)
            return null
        return PopupWindowStyle.workspaceBackdrop(frame)
    }
    Connections {
        target: frame.popup
        enabled: frame.popup !== null
        function onAboutToShow() { PopupWindowStyle.watchPopup(frame.popup) }
        function onClosed() { PopupWindowStyle.unwatchPopup(frame.popup) }
    }

    // Collect ancestor offsets so the captured strip tracks popup moves and
    // menu cascades without polling during the open animation.
    function ancestorOffset(item: Item): point {
        let x = 0
        let y = 0
        for (let current = item; current; current = current.parent) {
            x += current.x
            y += current.y
        }
        return Qt.point(x, y)
    }

    RectangularShadow {
        anchors.fill: cardSurface
        visible: frame.visible
        z: -2
        radius: frame.cornerRadius
        color: Theme.shadowPopup
        blur: Theme.light ? 28 : 40
        spread: 0
        offset: Qt.vector2d(0, Theme.light ? 5 : 6)
        cached: false
    }

    ShaderEffectSource {
        id: backdropSnapshot
        visible: false
        width: frame.width
        height: frame.height
        sourceItem: frame.blurActive ? frame.backdropSource : null
        sourceRect: {
            if (!frame.blurActive || !frame.backdropSource)
                return Qt.rect(0, 0, 0, 0)
            // Register x/y reads on every ancestor as binding dependencies.
            frame.ancestorOffset(frame)
            frame.ancestorOffset(frame.backdropSource)
            const origin = frame.mapToItem(frame.backdropSource, 0, 0)
            return Qt.rect(origin.x, origin.y, frame.width, frame.height)
        }
        live: frame.blurActive
        recursive: false
        hideSource: false
    }

    Rectangle {
        id: blurMask
        anchors.fill: parent
        visible: false
        layer.enabled: true
        radius: frame.cornerRadius
        color: "white"
    }

    MultiEffect {
        anchors.fill: parent
        visible: frame.blurActive
        z: -1
        source: backdropSnapshot
        autoPaddingEnabled: false
        blurEnabled: true
        blur: 0.9
        blurMax: 48
        saturation: -0.08
        maskEnabled: true
        maskSource: blurMask
    }

    ControlSurface {
        id: cardSurface
        anchors.fill: parent
        radius: frame.cornerRadius
        fill: PopupWindowStyle.popupSurface(Theme.surfacePopup, Theme.light)
        stroke: Theme.popupBorder
    }
}
