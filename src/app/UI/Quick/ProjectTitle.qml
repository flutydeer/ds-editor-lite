pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "ScreenGeometry.js" as Geometry

Item {
    id: root
    required property var colors
    required property font labelFont
    required property int textInset
    required property int arrowAreaWidth
    property string title
    property bool expanded: false
    property point windowOrigin
    Layout.minimumWidth: 80
    implicitHeight: 28
    signal menuRequested(bool keyboard)
    signal titleHovered(bool hovered)

    Basic.Button {
        id: button
        objectName: "projectTitleButton"
        anchors.fill: parent
        padding: 0
        horizontalPadding: 0
        focusPolicy: Qt.TabFocus
        hoverEnabled: true
        text: root.title
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: text
        Accessible.onPressAction: root.menuRequested(true)
        readonly property color fill: root.expanded ? root.colors.hover
                                      : down ? root.colors.pressed
                                      : hovered && enabled ? root.colors.hover : "transparent"
        onPressed: root.menuRequested(false)
        onHoveredChanged: root.titleHovered(hovered)
        Keys.onPressed: (event) => {
            if ([Qt.Key_Space, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Down].includes(event.key)) {
                event.accepted = true
                if (!event.isAutoRepeat)
                    root.menuRequested(true)
            }
        }

        background: ScreenControlShape {
            originRoot: root
            rootOrigin: root.windowOrigin
            fill: button.fill
            stroke: button.visualFocus ? root.colors.focus : "transparent"
            inset: 0.5
            radius: 3.5
        }
        contentItem: Item {
            ScreenLabel {
                x: root.textInset
                width: Math.max(0, parent.width - root.textInset - root.arrowAreaWidth)
                height: parent.height
                originRoot: root.Window.contentItem || root
                rootOrigin: Geometry.renderOffset(root, root.windowOrigin)
                text: root.title
                font: root.labelFont
                color: root.colors.ink
                backgroundColor: "transparent"
                screenMaskOnAlpha: true
                alignToScenePixelCenters: true
            }
            PixelAlignedImage {
                width: 16
                height: 16
                originRoot: root
                rootOrigin: root.windowOrigin
                x: parent.width - (root.arrowAreaWidth + width) / 2
                y: (parent.height - height) / 2
                source: "image://editor-icons/chevron_down_16_regular/16/"
                        + root.colors.ink.toString().slice(1) + "/" + Screen.devicePixelRatio
            }
        }
    }
}
