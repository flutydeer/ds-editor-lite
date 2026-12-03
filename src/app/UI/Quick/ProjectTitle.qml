pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: root
    required property var colors
    required property font labelFont
    required property int textInset
    required property int arrowAreaWidth
    property string title
    property bool expanded: false
    property point windowOrigin
    signal menuRequested()
    signal titleHovered(bool hovered)

    Basic.Button {
        id: button
        anchors.fill: parent
        padding: 0
        horizontalPadding: 0
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        text: root.title
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: text
        Accessible.onPressAction: root.menuRequested()
        readonly property color fill: root.expanded ? root.colors.hover
                                      : down ? root.colors.pressed
                                      : hovered && enabled ? root.colors.hover : "transparent"
        onPressed: root.menuRequested()
        onHoveredChanged: root.titleHovered(hovered)

        background: ScreenControlShape {
            originRoot: root
            rootOrigin: root.windowOrigin
            fill: button.fill
            inset: 0.5
            radius: 3.5
        }
        contentItem: Item {
            ScreenLabel {
                x: root.textInset
                width: Math.max(0, parent.width - root.textInset - root.arrowAreaWidth)
                height: parent.height
                originRoot: root
                rootOrigin: root.windowOrigin
                text: root.title
                font: root.labelFont
                color: root.colors.ink
                backgroundColor: Qt.tint(root.colors.surface, button.fill)
            }
            Image {
                width: 16
                height: 16
                readonly property real dpr: Screen.devicePixelRatio
                readonly property real arrowX: parent.width - (root.arrowAreaWidth + width) / 2
                x: (Math.round((root.windowOrigin.x + arrowX) * dpr)
                    - Math.round(root.windowOrigin.x * dpr)) / dpr
                y: (Math.round((root.windowOrigin.y + (parent.height - height) / 2) * dpr)
                    - Math.round(root.windowOrigin.y * dpr)) / dpr
                source: "image://editor-icons/chevron_down_16_regular/16/"
                        + root.colors.ink.toString().slice(1) + "/" + dpr
                smooth: false
            }
        }
    }
}
