pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: button
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: Theme.surfacePanel
    property color underlay: "transparent"
    property int minimumLabelWidth: 0
    property bool outlined: true
    property bool clipLabel: false
    property bool accented: highlighted
    readonly property string displayLabel: text.replace(/&&|&/g, mark => mark === "&&" ? "&" : "")
    Accessible.name: displayLabel
    readonly property color fill: accented
        ? (!enabled ? Theme.controlFillCheckedDisabled : down ? Theme.accentPressed
                 : hovered ? Theme.accentHover : Theme.accentDefault)
        : (!enabled ? Theme.controlFillDisabled : down ? Theme.controlFillPressed
                 : hovered ? Theme.controlFillHover : Theme.controlFillDefault)
    implicitHeight: 28
    implicitWidth: Math.max(minimumLabelWidth, label.implicitWidth + 26)
    hoverEnabled: true
    padding: 0
    contentItem: ScreenLabel {
        id: label
        text: button.text
        mnemonicFlags: platformMnemonicFlags
        font: button.font
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
        horizontalAlignment: Qt.AlignHCenter
        clipGlyphs: button.clipLabel
        elide: button.clipLabel ? Qt.ElideNone : Qt.ElideRight
        backgroundColor: Qt.tint(Qt.tint(button.underlyingColor, button.underlay), button.fill)
        color: button.accented
            ? (!button.enabled ? Theme.controlForegroundCheckedDisabled
                            : button.down ? Theme.controlForegroundCheckedPressed : Theme.textOnAccent)
            : (!button.enabled ? Theme.controlForegroundDisabled
                            : button.down ? Theme.controlForegroundPressed : Theme.controlForegroundDefault)
    }
    background: ScreenControlShape {
        radius: 4
        fill: button.fill
        underlay: button.underlay
        stroke: button.visualFocus ? Theme.accentDefault
                : button.outlined ? Theme.controlBorderDefault : "transparent"
        originRoot: button.originRoot
        rootOrigin: button.rootOrigin
    }
}
