import QtQuick
import DsEditor.Theme

Item {
    id: caption
    property string title
    property int leadingInset: 12
    property int trailingInset: 6
    property int elide: Qt.ElideRight
    property font titleFont
    property color ink: Theme.textPrimary
    Accessible.role: Accessible.StaticText
    Accessible.name: title
    ThemedLabel {
        anchors.fill: parent
        // Shrink the leading margin before eliding a narrow window title.
        anchors.leftMargin: Math.min(caption.leadingInset,
            Math.max(4, Math.floor(caption.width - implicitWidth - caption.trailingInset)))
        anchors.rightMargin: caption.trailingInset
        text: caption.title
        font: caption.titleFont
        color: caption.ink
        elide: caption.elide
        clip: caption.elide === Qt.ElideNone
    }
}
