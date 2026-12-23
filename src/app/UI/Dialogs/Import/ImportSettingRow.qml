pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    id: row
    property string title
    property string description
    property bool showDivider: true
    default property alias controlData: controlSlot.data

    readonly property bool hasDescription: description.length > 0
    readonly property int verticalPadding: hasDescription ? 10 : 7

    width: parent ? parent.width : implicitWidth
    implicitWidth: Math.max(0, titleMetrics.advanceWidth(title))
        + controlSlot.width + 12 + 36
    implicitHeight: Math.max(42,
        Math.max(leftColumn.implicitHeight + 2 * verticalPadding,
                 controlSlot.height + 2 * verticalPadding))

    FontMetrics {
        id: titleMetrics
        font: ControlStyle.controlFont
    }

    Column {
        id: leftColumn
        x: 12
        y: Math.round((row.height - height) / 2)
        width: Math.max(0, row.width - x - controlSlot.width - 12 - 12)
        spacing: 2

        ThemedLabel {
            width: parent.width
            height: 19
            text: row.title
            font: ControlStyle.controlFont
            color: Theme.textPrimary
            wrapMode: Text.NoWrap
        }
        ThemedLabel {
            visible: row.hasDescription
            width: parent.width
            text: row.description
            font: UiMetrics.labelFont(ControlStyle.controlFont, 12)
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    Item {
        id: controlSlot
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: childrenRect.width
        height: childrenRect.height
    }

    PixelAlignedRect {
        visible: row.showDivider
        edge: Qt.TopEdge
        x: 12
        y: row.height - 1
        width: Math.max(0, row.width - 24)
        height: 1
        color: Theme.borderSubtle
    }
}
