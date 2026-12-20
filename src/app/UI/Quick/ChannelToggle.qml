pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control
    required property bool muteButton
    required property bool active
    width: UiMetrics.compactHeight
    height: UiMetrics.compactHeight
    padding: 0
    horizontalPadding: 0
    text: muteButton ? "M" : "S"
    hoverEnabled: true
    readonly property color ink: !active ? Theme.textPrimary
                                      : muteButton ? Theme.buttonMuteCheckedForeground
                                                   : Theme.buttonSoloCheckedForeground
    readonly property color fill: {
        if (!active)
            return down ? Theme.controlFillPressed : hovered ? Theme.controlFillHover : Theme.controlFillDefault
        if (muteButton)
            return down ? Theme.buttonMuteCheckedPressedFill
                        : hovered ? Theme.buttonMuteCheckedHoverFill : Theme.buttonMuteCheckedFill
        return down ? Theme.buttonSoloCheckedPressedFill
                    : hovered ? Theme.buttonSoloCheckedHoverFill : Theme.buttonSoloCheckedFill
    }
    Accessible.checkable: true
    Accessible.checked: active
    Accessible.name: muteButton ? qsTranslate("ChannelView", "Mute") : qsTranslate("ChannelView", "Solo")
    contentItem: ThemedLabel {
        text: control.text
        font: control.font
        color: control.ink
        horizontalAlignment: Qt.AlignHCenter
    }
    background: ControlSurface {
        underlay: Theme.controlFillDefault
        fill: control.fill
        radius: UiMetrics.fieldRadius
        focusColor: control.visualFocus && (Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast) ? control.palette.highlight : "transparent"
    }
}
