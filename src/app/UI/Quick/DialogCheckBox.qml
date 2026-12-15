pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.CheckBox {
    id: box
    property string mnemonicText: ""
    text: mnemonicText.replace(/&&|&/g, mark => mark === "&&" ? mark : "")
    Accessible.name: mnemonicText ? text.replace(/&&/g, "&") : text
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    spacing: 6
    padding: 0
    leftPadding: indicator.width + spacing
    implicitWidth: leftPadding + Math.ceil(implicitContentWidth)
    implicitHeight: Math.max(indicator.height, contentItem.implicitHeight)
    indicator: CheckIndicator {
        checkState: box.checkState
        down: box.down
        hovered: box.hovered
        y: Math.floor((box.height - height) / 2)
    }
    contentItem: MnemonicLabel {
        sourceText: box.mnemonicText || box.text.replace(/&/g, "&&")
        font: box.font
        elide: Qt.ElideNone
        color: box.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
    }
}
