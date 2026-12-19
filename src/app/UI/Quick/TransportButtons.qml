pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Item {
    id: strip
    implicitWidth: buttons.implicitWidth
    implicitHeight: buttons.implicitHeight

    required property QtObject playback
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
        height: UiMetrics.controlHeight
        padding: 0
        horizontalPadding: 0
        hoverEnabled: true
        Accessible.name: text
        Accessible.description: hint !== text ? hint : ""
        // The controllers publish the checked state after accepting the action.
        Accessible.checkable: toggle
        Accessible.checked: checked
        property bool leading: false
        contentItem: EditorIcon {
            glyph: button.glyph
            tint: !button.enabled ? Theme.iconDisabled
                : button.checked ? button.selectedIcon : Theme.iconPrimary
        }
        background: Rectangle {
            topLeftRadius: button.leading ? 4 : 0
            bottomLeftRadius: topLeftRadius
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

        TransportButton {
            leading: true
            objectName: "btnStop"
            text: qsTranslate("PlaybackView", "Stop")
            glyph: "stop_16_regular"
            onClicked: strip.playback.stopTriggered()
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
