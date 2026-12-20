pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import QtQuick.Layouts
import DsEditor.Theme

Item {
    id: header
    required property var summary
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
            ThemedLabel {
                text: row.text
                font: row.entry.font
                color: Theme.textPrimary
                horizontalAlignment: row.entry.alignment
                wrapMode: Text.WordWrap
                clip: true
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
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
    ColumnLayout {
        id: labels
        anchors.fill: parent
        anchors.leftMargin: UiMetrics.sectionSpacing
        anchors.rightMargin: UiMetrics.sectionSpacing
        anchors.topMargin: UiMetrics.sectionSpacing
        spacing: 8
        Label { objectName: "DialogTitleLabel"; entry: header.summary.heading }
        Label { objectName: "DialogMessageLabel"; entry: header.summary.description }
    }
}
