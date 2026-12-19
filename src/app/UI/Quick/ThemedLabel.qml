import QtQuick
import DsEditor.Theme

Text {
    textFormat: Text.PlainText
    verticalAlignment: Text.AlignVCenter
    elide: wrapMode === Text.NoWrap ? Text.ElideRight : Text.ElideNone
    color: Theme.textPrimary
}
