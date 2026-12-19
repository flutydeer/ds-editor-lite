import QtQuick
import DsEditor.Controls

ThemedLabel {
    required property string sourceText
    property bool plain: false
    property bool underline: ControlStyle.showMnemonics
    textFormat: !plain && underline ? Text.StyledText : Text.PlainText
    text: plain ? sourceText : ControlStyle.mnemonicText(sourceText, underline)
}
