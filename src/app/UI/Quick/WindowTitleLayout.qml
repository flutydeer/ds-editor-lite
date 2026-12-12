pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Layouts
import "ScreenGeometry.js" as Geometry

Item {
    id: bar
    property bool menuShown: true
    property int leadingMargin: 6
    property bool reserveTrafficLights: false
    property int iconInset: 0
    property bool mirrored: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property point sceneOrigin: Geometry.screenOrigin(bar, null, Qt.point(0, 0))
    readonly property color dividerColor: Theme.borderSubtle
    property real lineWidth: 1
    property real lineMargin: 12
    readonly property real dividerWidth: 8
    readonly property real trailingGap: 6
    readonly property alias trafficSlot: traffic
    readonly property alias menuSlot: menu
    readonly property alias selectorSlot: selector
    readonly property alias captionSlot: caption
    readonly property alias actionsSlot: actions
    readonly property alias playbackSlot: playback
    readonly property alias minimizeSlot: minimize
    readonly property alias maximizeSlot: maximize
    readonly property alias closeSlot: close
    readonly property list<Item> dividers: [beforeSelector, beforeCaption, beforeActions]

    readonly property real firstX: leadingMargin + iconInset + traffic.width
    readonly property real trailingWidth: playback.width + trailingGap + minimize.width
                                         + maximize.width + close.width
    readonly property real fixedWidth: firstX + trailingWidth + actions.width
        + beforeSelector.width + beforeCaption.width + beforeActions.width
    readonly property real flexibleWidth: width - fixedWidth
    readonly property real trailingStart: width - trailingWidth
    readonly property real trailingPixelOffset: !mirrored && trailingStart >= actions.leading + actions.width
        ? Geometry.anchoredExtent(sceneOrigin.x, width, Screen.devicePixelRatio) - width : 0
    readonly property real minimumWidth: fixedWidth + menu.minimum + selector.minimum + caption.minimum
    readonly property real preferredForWidth: fixedWidth + menu.preferred + selector.width + caption.minimum
    implicitWidth: fixedWidth + menu.preferred + selector.preferred + caption.minimum
    implicitHeight: 40
    signal backgroundDoubleClicked()

    TapHandler {
        enabled: !!bar.Window.window
        acceptedButtons: Qt.LeftButton
        gesturePolicy: TapHandler.DragThreshold
        onDoubleTapped: (eventPoint) => {
            const occupied = [traffic, menu, selector, actions, playback, minimize, maximize, close]
            if (!occupied.some(item => item.visible && item.contains(item.mapFromItem(bar, eventPoint.position))))
                bar.backgroundDoubleClicked()
        }
    }

    function followSceneOrigin(control: Item) {
        control.windowOrigin = Qt.binding(function() {
            return Geometry.screenOrigin(control, bar, bar.sceneOrigin)
        })
    }

    function mountControl(control: Item, section: Item) {
        control.parent = section
        control.anchors.fill = section
        followSceneOrigin(control)
    }

    Component {
        id: inlineMenu
        MainMenuStrip {
            anchors.fill: parent
            windowOrigin: Geometry.screenOrigin(menu, bar, bar.sceneOrigin)
        }
    }
    function createMenuStrip(controller: QtObject): Item {
        return inlineMenu.createObject(menu, {controller: controller})
    }

    Component {
        id: inlineCaption
        WindowCaption {
            id: label
            anchors.fill: parent
            Layout.minimumWidth: 88
            Layout.fillHeight: true
            documentCaption: true
            windowOrigin: Geometry.screenOrigin(label, bar, bar.sceneOrigin)
        }
    }
    function createCaption(leadingInset: int): Item {
        return inlineCaption.createObject(caption, { leadingInset: leadingInset })
    }

    component Slot: Item {
        required property real leading
        property bool available: true
        property bool trailingControl: false
        readonly property Item control: children.length ? children[0] : null
        readonly property bool present: available && control !== null
        readonly property real minimum: present ? Math.max(0, control.Layout.minimumWidth) : 0
        readonly property real preferred: present ? control.implicitWidth : 0
        visible: present
        width: preferred
        x: bar.mirrored ? bar.width - leading - width
                        : leading + (trailingControl ? bar.trailingPixelOffset : 0)
        height: Math.min(bar.height, control && !control.Layout.fillHeight
                         && control.implicitHeight > 0 ? control.implicitHeight : bar.height)
        y: Math.floor((bar.height - height) / 2)
    }
    component Divider: Item {
        required property bool needed
        required property real leading
        x: bar.mirrored ? bar.width - leading - width : leading
        visible: needed
        width: needed ? bar.dividerWidth : 0
        height: bar.height
        ScreenControlShape {
            x: (parent.width - width) / 2
            y: bar.lineMargin - bar.lineWidth / 2
            width: bar.lineWidth
            height: Math.max(0, parent.height - 2 * bar.lineMargin + bar.lineWidth)
            radius: bar.lineWidth / 2
            originRoot: bar
            rootOrigin: bar.sceneOrigin
            fill: bar.dividerColor
        }
    }

    Item {
        id: traffic
        visible: bar.reserveTrafficLights
        width: visible ? 74 : 0
        height: bar.height
        x: bar.mirrored ? bar.width - bar.leadingMargin - width : bar.leadingMargin
    }
    Slot {
        id: menu
        available: bar.menuShown
        leading: bar.firstX
        // Keep the full menu until the project selector reaches its minimum.
        width: Math.min(preferred, Math.max(minimum, bar.flexibleWidth - selector.minimum - caption.minimum))
    }
    Divider { id: beforeSelector; leading: menu.leading + menu.width; needed: selector.present && menu.present }
    Slot {
        id: selector
        leading: beforeSelector.leading + beforeSelector.width
        width: Math.min(preferred, Math.max(minimum, bar.flexibleWidth - menu.width - caption.minimum))
    }
    Divider {
        id: beforeCaption
        leading: selector.leading + selector.width
        needed: caption.present && (menu.present || selector.present)
    }
    Slot {
        id: caption
        leading: beforeCaption.leading + beforeCaption.width
        width: present ? Math.max(minimum, bar.flexibleWidth - menu.width - selector.width) : 0
    }
    Divider {
        id: beforeActions
        leading: caption.leading + caption.width
        needed: actions.present && (menu.present || selector.present || caption.present)
    }
    Slot { id: actions; leading: beforeActions.leading + beforeActions.width }
    Slot {
        id: playback
        leading: Math.max(actions.leading + actions.width, bar.trailingStart)
        trailingControl: true
    }
    Slot { id: minimize; leading: playback.leading + playback.width + bar.trailingGap; trailingControl: true }
    Slot { id: maximize; leading: minimize.leading + minimize.width; trailingControl: true }
    Slot { id: close; leading: maximize.leading + maximize.width; trailingControl: true }
}
