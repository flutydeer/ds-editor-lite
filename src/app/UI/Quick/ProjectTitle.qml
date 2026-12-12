pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "ScreenGeometry.js" as Geometry

Item {
    id: root
    required property QtObject controller
    readonly property font labelFont: controller.labelFont
    required property int textInset
    required property int arrowAreaWidth
    readonly property string title: controller.title
    readonly property bool expanded: controller.expanded
    property point windowOrigin
    Layout.minimumWidth: 80
    implicitHeight: 28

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
        Accessible.onPressAction: root.controller.togglePopup(true)
        readonly property color fill: root.expanded ? Theme.controlFillDefault
                                      : down ? Theme.controlFillHover
                                      : hovered && enabled ? Theme.controlFillDefault : "transparent"
        onPressed: root.controller.togglePopup(false)
        onHoveredChanged: root.controller.showTitleHint(hovered)
        Keys.onPressed: (event) => {
            if ([Qt.Key_Space, Qt.Key_Return, Qt.Key_Enter, Qt.Key_Down].includes(event.key)) {
                event.accepted = true
                if (!event.isAutoRepeat)
                    root.controller.togglePopup(true)
            }
        }

        background: ScreenControlShape {
            originRoot: root
            rootOrigin: root.windowOrigin
            fill: button.fill
            stroke: button.visualFocus ? Theme.controlBorderFocus : "transparent"
            inset: 0.5
            radius: 3.5
        }
        contentItem: Item {
            ScreenLabel {
                x: root.textInset
                width: Math.max(0, parent.width - root.textInset - root.arrowAreaWidth)
                height: parent.height
                originRoot: root.Window.contentItem || root
                rootOrigin: Geometry.originOffset(root, root.windowOrigin)
                text: root.title
                font: root.labelFont
                color: Theme.controlForegroundDefault
                backgroundColor: "transparent"
                alignToScenePixelCenters: true
            }
            PixelAlignedImage {
                width: 16
                height: 16
                originRoot: root
                rootOrigin: root.windowOrigin
                x: parent.width - (root.arrowAreaWidth + width) / 2
                y: (parent.height - height) / 2
                source: Icons.source("chevron_down_16_regular",
                        Theme.controlForegroundDefault, Screen.devicePixelRatio)
            }
        }
    }
}
