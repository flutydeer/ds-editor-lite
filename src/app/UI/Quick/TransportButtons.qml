pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: strip
    implicitWidth: buttons.implicitWidth
    implicitHeight: buttons.implicitHeight

    required property var colors
    required property var labels
    property bool playing: false
    property bool paused: false
    property bool looping: false
    property bool autoPageTurn: false
    property bool autoPageTurnAvailable: true
    property point windowOrigin: parent ? parent.mapToItem(null, x, y) : Qt.point(x, y)
    property bool embedded: false
    readonly property real dpr: Math.fround(Screen.devicePixelRatio)
    readonly property bool highContrast: Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast
    signal stopRequested()
    signal playRequested()
    signal pauseRequested()
    signal loopRequested()
    signal autoPageTurnRequested()
    signal hintRequested(string label)

    component TransportButton: Basic.Button {
        id: button
        required property string glyph
        property string hint: text
        property bool toggle: false
        property bool available: true
        property color selectedFill: strip.colors.selection
        property color selectedIcon: strip.colors.accent
        readonly property color fill: !available ? strip.colors.unavailable
                                      : checked ? selectedFill : down ? strip.colors.pressed
                                      : hovered ? strip.colors.hover : strip.colors.fill
        width: 40
        height: 28
        padding: 0
        hoverEnabled: true
        Accessible.name: text
        Accessible.description: hint !== text ? hint : ""
        // The controllers publish the checked state after accepting the action.
        Accessible.checkable: toggle
        Accessible.checked: checked
        readonly property real originX: strip.windowOrigin.x + x
        readonly property real originY: strip.windowOrigin.y + y
        function aligned(value: real): real {
            return Math.round(value * strip.dpr) / strip.dpr
        }
        contentItem: Item {
            Image {
                width: 16
                height: 16
                x: button.aligned(button.originX + (parent.width - width) / 2) - button.originX
                y: button.aligned(button.originY + (parent.height - height) / 2) - button.originY
                readonly property color tint: !button.enabled ? strip.colors.disabledIcon
                                              : button.checked ? button.selectedIcon : strip.colors.icon
                source: "image://editor-icons/" + button.glyph + "/16/"
                        + tint.toString().slice(1) + "/" + strip.dpr
                smooth: false
            }
        }
        background: Rectangle {
            x: button.aligned(button.originX) - button.originX
            y: button.aligned(button.originY) - button.originY
            width: button.aligned(button.originX + button.width) - button.aligned(button.originX)
            height: button.aligned(button.originY + button.height) - button.aligned(button.originY)
            color: button.fill
            border.width: button.visualFocus && strip.highContrast ? 1 : 0
            border.color: button.palette.highlight
        }
        onHoveredChanged: strip.hintRequested(hovered ? hint : "")
        onHintChanged: if (hovered) strip.hintRequested(hint)
        onPressed: strip.hintRequested("")
    }

    Row {
        id: buttons
        spacing: 1
        // An embedded scene starts at the nearest physical pixel in its top-level window.
        x: strip.embedded ? strip.windowOrigin.x - Math.round(strip.windowOrigin.x * strip.dpr) / strip.dpr : 0
        y: strip.embedded ? strip.windowOrigin.y - Math.round(strip.windowOrigin.y * strip.dpr) / strip.dpr : 0

        TransportButton {
            id: stop
            objectName: "btnStop"
            text: strip.labels.stop
            glyph: "stop_16_regular"
            onClicked: strip.stopRequested()
            // Paint the rounded cap at its physical origin to preserve fractional edge coverage.
            background: Canvas {
                id: cap
                x: stop.aligned(stop.originX) - stop.originX
                y: stop.aligned(stop.originY) - stop.originY
                width: stop.width
                height: stop.height
                antialiasing: true
                smooth: false
                readonly property color fill: stop.fill
                onFillChanged: requestPaint()
                onXChanged: requestPaint()
                onYChanged: requestPaint()
                onCanvasSizeChanged: requestPaint()
                Connections {
                    target: strip
                    function onDprChanged() { cap.requestPaint() }
                }
                onPaint: {
                    const context = getContext("2d")
                    context.reset()
                    context.clearRect(0, 0, width, height)
                    context.translate(-x, -y)
                    context.beginPath()
                    context.moveTo(4, 0)
                    context.lineTo(width, 0)
                    context.lineTo(width, height)
                    context.lineTo(4, height)
                    context.arc(4, height - 4, 4, Math.PI / 2, Math.PI, false)
                    context.lineTo(0, 4)
                    context.arc(4, 4, 4, Math.PI, 1.5 * Math.PI, false)
                    context.closePath()
                    context.fillStyle = fill
                    context.fill()
                }
                Rectangle {
                    anchors.fill: parent
                    visible: stop.visualFocus && strip.highContrast
                    color: "transparent"
                    border.width: 1
                    border.color: stop.palette.highlight
                    topLeftRadius: 4
                    bottomLeftRadius: 4
                }
            }
        }
        TransportButton {
            objectName: "btnPlay"
            text: strip.labels.play
            hint: strip.labels.playHint
            toggle: true
            checked: strip.playing
            selectedFill: strip.colors.playing
            glyph: "play_16_regular"
            onClicked: strip.playRequested()
        }
        TransportButton {
            objectName: "btnPause"
            text: strip.labels.pause
            toggle: true
            checked: strip.paused
            selectedFill: strip.colors.paused
            selectedIcon: strip.colors.warning
            glyph: "pause_16_regular"
            onClicked: strip.pauseRequested()
        }
        TransportButton {
            objectName: "btnLoop"
            text: strip.labels.loop
            toggle: true
            checked: strip.looping
            glyph: "arrow_repeat_all_16_regular"
            onClicked: strip.loopRequested()
        }
        TransportButton {
            objectName: "btnAutoPageTurn"
            text: strip.labels.autoPageTurn
            toggle: true
            checked: strip.autoPageTurn
            available: strip.autoPageTurnAvailable
            glyph: "arrow_right_16_regular"
            onClicked: strip.autoPageTurnRequested()
        }
    }
}
