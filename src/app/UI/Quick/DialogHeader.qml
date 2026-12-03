pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

Item {
    id: header
    property var heading: null
    property var description: null
    property color surface: palette.window
    property point windowOrigin: Qt.point(0, 0)
    implicitHeight: labels.implicitHeight + 12
    implicitWidth: labels.implicitWidth + 24

    component Label: Loader {
        id: row
        required property var entry
        readonly property string text: entry?.text ?? ""
        active: !!entry
        visible: active
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: item?.implicitHeight ?? 0
        Layout.preferredHeight: Layout.minimumHeight
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        sourceComponent: entry?.rich ? richText : plainText

        Component {
            id: plainText
            ScreenLabel {
                text: row.text
                font: row.entry.font
                color: row.entry.ink
                backgroundColor: header.surface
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
                color: row.entry.ink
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
        Label { objectName: "DialogTitleLabel"; entry: header.heading }
        Label { objectName: "DialogMessageLabel"; entry: header.description }
    }
}
