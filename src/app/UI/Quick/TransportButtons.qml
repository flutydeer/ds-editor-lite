pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Item {
    id: strip
    implicitWidth: buttons.implicitWidth
    implicitHeight: buttons.implicitHeight

    required property QtObject playback
    property point windowOrigin: parent ? parent.mapToItem(null, x, y) : Qt.point(x, y)
    property bool embedded: false
    readonly property real dpr: Math.fround(Screen.devicePixelRatio)
    readonly property bool highContrast: Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast

    component TransportButton: Basic.Button {
        id: button
        required property string glyph
        property string hint: text
        property bool toggle: false
        property bool available: true
        property color selectedFill: Theme.selectionFill
        property color selectedIcon: Theme.accentDefault
        readonly property color fill: !available ? Theme.controlFillDisabled
                                      : checked ? selectedFill : down ? Theme.controlFillPressed
                                      : hovered ? Theme.controlFillHover : Theme.surfaceRaised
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
            PixelAlignedImage {
                width: 16
                height: 16
                originRoot: strip
                rootOrigin: strip.windowOrigin
                x: (parent.width - width) / 2
                y: (parent.height - height) / 2
                readonly property color tint: !button.enabled ? Theme.iconDisabled
                                              : button.checked ? button.selectedIcon : Theme.iconPrimary
                source: Icons.source(button.glyph, tint, strip.dpr)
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
        onHoveredChanged: strip.playback.showHint(hovered ? hint : "", button)
        onHintChanged: if (hovered) strip.playback.showHint(hint, button)
        onPressed: strip.playback.showHint("", null)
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
            text: qsTranslate("PlaybackView", "Stop")
            glyph: "stop_16_regular"
            onClicked: strip.playback.stopTriggered()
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
            text: qsTranslate("PlaybackView", "Play")
            hint: strip.playback.buffering ? qsTranslate("PlaybackView", "Waiting for synthesis")
                                          : text
            toggle: true
            checked: strip.playback.playing
            selectedFill: Theme.playbackControlPlayingFill
            glyph: "play_16_regular"
            onClicked: strip.playback.playTriggered()
        }
        TransportButton {
            objectName: "btnPause"
            text: qsTranslate("PlaybackView", "Pause")
            toggle: true
            checked: strip.playback.paused
            selectedFill: Theme.playbackControlPausedFill
            selectedIcon: Theme.statusWarning
            glyph: "pause_16_regular"
            onClicked: strip.playback.pauseTriggered()
        }
        TransportButton {
            objectName: "btnLoop"
            text: qsTranslate("PlaybackView", "Loop")
            toggle: true
            checked: strip.playback.looping
            glyph: "arrow_repeat_all_16_regular"
            onClicked: strip.playback.toggleLoop()
        }
        TransportButton {
            objectName: "btnAutoPageTurn"
            text: qsTranslate("PlaybackView", "Auto Page Turn")
            toggle: true
            checked: strip.playback.autoPageTurn
            available: strip.playback.autoPageTurnAvailable
            glyph: "arrow_right_16_regular"
            onClicked: strip.playback.toggleAutoPageTurn()
        }
    }
}
