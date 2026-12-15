import QtQuick
import DsEditor.Controls

ThemedLabel {
    required property string sourceText
    property bool underline: ControlStyle.showMnemonics
    textFormat: underline ? Text.StyledText : Text.PlainText
    text: ControlStyle.mnemonicText(sourceText, underline)
}
