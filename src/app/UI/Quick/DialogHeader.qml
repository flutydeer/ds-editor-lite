pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import DsEditor.Theme

Item {
    id: header
    required property var summary
    property point windowOrigin: Qt.point(0, 0)
    implicitHeight: labels.implicitHeight + 12
    implicitWidth: labels.implicitWidth + 24

    component Label: Loader {
        id: row
        required property var entry
        readonly property string text: entry.text
        active: text.length > 0
        visible: active
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: item?.implicitHeight ?? 0
        Layout.preferredHeight: Layout.minimumHeight
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        sourceComponent: entry.rich ? richText : plainText

        Component {
            id: plainText
            ScreenLabel {
                text: row.text
                font: row.entry.font
                color: Theme.textPrimary
                backgroundColor: Theme.surfaceWindow
                horizontalAlignment: row.entry.alignment
                wrap: true
                clipGlyphs: true
                originRoot: header
                rootOrigin: header.windowOrigin
            }
        }
        Component {
            id: richText
            Text {
                text: row.text
                font: row.entry.font
                color: Theme.textPrimary
                textFormat: Text.RichText
                wrapMode: Text.WordWrap
                renderType: Text.NativeRendering
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
    ColumnLayout {
        id: labels
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        anchors.topMargin: 12
        spacing: 8
        Label { objectName: "DialogTitleLabel"; entry: header.summary.heading }
        Label { objectName: "DialogMessageLabel"; entry: header.summary.description }
    }
}
