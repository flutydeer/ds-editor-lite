import QtQuick
import DsEditor.Controls
import DsEditor.Theme

Item {
    width: parent.width
    implicitHeight: 8
    PixelAlignedRect {
        edge: Qt.TopEdge
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 1
        color: Theme.borderSubtle
    }
}
