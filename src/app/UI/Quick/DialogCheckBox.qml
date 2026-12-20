pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Basic.CheckBox {
    id: box
    property string mnemonicText: ""
    text: ControlStyle.mnemonicText(mnemonicText)
    Accessible.name: text
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    spacing: UiMetrics.controlSpacing
    padding: 0
    leftPadding: indicator.width + (text.length ? spacing : 0)
    implicitWidth: leftPadding + Math.ceil(implicitContentWidth)
    implicitHeight: Math.max(indicator.height, text.length ? implicitContentHeight : 0)
    indicator: CheckIndicator {
        checkState: box.checkState
        down: box.down
        hovered: box.hovered
        y: Math.floor((box.height - height) / 2)
    }
    contentItem: MnemonicLabel {
        sourceText: box.mnemonicText || box.text
        plain: !box.mnemonicText
        font: box.font
        elide: Qt.ElideNone
        color: box.enabled ? Theme.controlForegroundDefault : Theme.controlForegroundDisabled
    }
}
