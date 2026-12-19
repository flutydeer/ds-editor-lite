import QtQuick
import DsEditor.Controls

PixelAlignedRect {
    required property real boundaryY
    width: parent.width
    height: 2
    y: Math.max(0, Math.min(parent.height - height, boundaryY - height / 2))
    edge: y + height >= parent.height ? Qt.BottomEdge : Qt.TopEdge
}
