pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control
    required property bool muteButton
    required property Item originRoot
    required property point rootOrigin
    required property bool active
    property bool alignToScenePixelCenters: false
    required property color rowFill
    width: 24
    height: 24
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
    contentItem: ScreenLabel {
        alignToScenePixelCenters: control.alignToScenePixelCenters
        originRoot: control.originRoot
        rootOrigin: control.rootOrigin
        text: control.text
        font: control.font
        color: control.ink
        horizontalAlignment: Qt.AlignHCenter
        backgroundColor: Qt.tint(Qt.tint(control.rowFill, Theme.controlFillDefault), control.fill)
    }
    background: ScreenControlShape {
        originRoot: control.originRoot
        rootOrigin: control.rootOrigin
        fill: control.fill
        underlay: Theme.controlFillDefault
        radius: 4
        focusColor: control.visualFocus && (Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast) ? control.palette.highlight : "transparent"
    }
}
