import QtQuick
import "ScreenGeometry.js" as Geometry

Item {
    id: caption
    property string title
    property int leadingInset: 12
    property int trailingInset: 6
    property int elide: Qt.ElideRight
    property font titleFont
    property color ink
    property color surface
    property bool documentCaption: false
    property point windowOrigin: Qt.point(0, 0)
    Accessible.role: Accessible.StaticText
    Accessible.name: title
    ScreenLabel {
        anchors.fill: parent
        anchors.leftMargin: caption.leadingInset
        anchors.rightMargin: caption.trailingInset
        text: caption.title
        font: caption.titleFont
        color: caption.ink
        backgroundColor: caption.documentCaption ? "transparent" : caption.surface
        translucentSurface: !caption.documentCaption
        screenMaskOnAlpha: caption.documentCaption
        alignToScenePixelCenters: caption.documentCaption
        originRoot: caption.documentCaption ? (caption.Window.contentItem || caption) : caption
        rootOrigin: caption.documentCaption ? Geometry.renderOffset(caption, caption.windowOrigin)
                                            : caption.windowOrigin
        elide: caption.elide
        clipGlyphs: caption.elide === Qt.ElideNone
    }
}
