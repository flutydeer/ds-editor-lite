pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry

Item {
    id: bounds
    required property Item form
    property alias kind: ink.kind
    property alias inactive: ink.inactive
    property alias active: ink.active
    property alias thumb: ink.thumb
    property alias thumbOn: ink.thumbOn
    property alias border: ink.border
    property alias position: ink.position
    property alias startPosition: ink.startPosition
    property alias thumbScale: ink.thumbScale
    FormStrokeRaster {
        id: ink
        readonly property real dpr: Math.fround(Screen.devicePixelRatio)
        readonly property point nominal: Geometry.screenOrigin(bounds, bounds.form, bounds.form.screenOrigin)
        readonly property point originOffset: Geometry.originOffset(bounds.form, bounds.form.screenOrigin)
        readonly property point snap: Geometry.snapOffset(nominal, originOffset, dpr)
        x: snap.x
        y: snap.y
        width: parent.width
        height: parent.height
        transform: Scale {
            xScale: Geometry.paintedTextureScale(ink.width, ink.dpr)
            yScale: Geometry.paintedTextureScale(ink.height, ink.dpr)
        }
    }
}
