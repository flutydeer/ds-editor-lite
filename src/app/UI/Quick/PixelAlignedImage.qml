pragma ComponentBehavior: Bound
import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: slot
    property alias source: bitmap.source
    property alias mirror: bitmap.mirror
    readonly property alias status: bitmap.status
    property Item originRoot
    property point rootOrigin

    Image {
        id: bitmap
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        // Nearest sampling needs whole texels in the window that actually renders the item.
        readonly property point scene: Geometry.screenOrigin(slot, null, Qt.point(0, 0))
        readonly property point offset: slot.originRoot ? Geometry.originOffset(slot.originRoot, slot.rootOrigin)
                                                       : Qt.point(0, 0)
        x: (Math.round((scene.x + offset.x) * dpr) - Math.round(offset.x * dpr)) / dpr - scene.x
        y: (Math.round((scene.y + offset.y) * dpr) - Math.round(offset.y * dpr)) / dpr - scene.y
        width: Math.round(slot.width * dpr) / dpr
        height: Math.round(slot.height * dpr) / dpr
        smooth: false
    }
}
