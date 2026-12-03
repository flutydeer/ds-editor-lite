import QtQuick

Item {
    id: caption
    property string title
    property int leadingInset: 12
    property int trailingInset: 6
    property int elide: Qt.ElideRight
    property font titleFont
    property color ink: palette.windowText
    property color surface: palette.window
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
        backgroundColor: caption.surface
        translucentSurface: true
        originRoot: caption
        rootOrigin: caption.windowOrigin
        elide: caption.elide
        clipGlyphs: caption.elide === Qt.ElideNone
    }
}
