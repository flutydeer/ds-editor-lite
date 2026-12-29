pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    property int minimumLabelWidth: 0
    property bool outlined: true
    property bool clipLabel: false
    property bool accented: highlighted
    Accessible.name: ControlStyle.mnemonicText(text, false)
    readonly property color fill: {
        if (flat && (!enabled || (!down && !hovered)))
            return "transparent"
        if (accented)
            return !enabled ? Theme.buttonPrimaryFillDisabled : down ? Theme.buttonPrimaryFillPressed
                : hovered ? Theme.buttonPrimaryFillHover : Theme.buttonPrimaryFill
        return !enabled ? Theme.controlFillDisabled : down ? Theme.controlFillPressed
            : hovered ? (flat ? Theme.accentSubtle : Theme.controlFillHover) : Theme.controlFillDefault
    }
    implicitHeight: UiMetrics.controlHeight
    implicitWidth: Math.max(minimumLabelWidth, Math.ceil(implicitContentWidth) + (outlined ? 26 : 24))
    hoverEnabled: true
    padding: 0
    contentItem: MnemonicLabel {
        sourceText: button.text
        font: button.font
        horizontalAlignment: Qt.AlignHCenter
        clip: button.clipLabel
        elide: button.clipLabel ? Qt.ElideNone : Qt.ElideRight
        color: button.accented
            ? (!button.enabled ? Theme.buttonPrimaryForegroundDisabled
                            : button.down ? Theme.buttonPrimaryForegroundPressed
                                          : Theme.buttonPrimaryForeground)
            : (!button.enabled ? Theme.controlForegroundDisabled
                            : button.down ? Theme.controlForegroundPressed : Theme.controlForegroundDefault)
    }
    background: ControlSurface {
        radius: UiMetrics.fieldRadius
        fill: button.fill
        // A filled action uses the same tint for its base and its state layer.
        underlay: button.outlined || button.flat ? "transparent" : button.fill
        stroke: button.visualFocus ? Theme.accentDefault
                : button.outlined && !button.flat ? Theme.controlBorderDefault : "transparent"
    }
}
