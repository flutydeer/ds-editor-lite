pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Basic.ComboBox {
    id: choice
    required property var colors
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: colors["surface.panel"]
    property bool showIndicator: true
    property int excludedIndex: -1
    property string enabledRole
    property alias popupType: choicePopup.popupType
    readonly property var optionMetrics: PopupWindowStyle.choiceMetrics(font, displayText)
    property real maximumPopupHeight: Math.max(32, (originRoot?.height ?? 0) - height - 24)
    readonly property real spaceForPopup: {
        const content = choice.Window.contentItem
        if (!content)
            return 0
        const y = Geometry.screenOrigin(choice, content, Qt.point(0, 0)).y
        return Math.max(0, y - choicePopup.topMargin,
                        content.height - y - choice.height - choicePopup.bottomMargin)
    }
    readonly property color fill: colors[!enabled ? "control.fill.disabled"
                                                  : hovered ? "control.fill.hover" : "control.fill.default"]
    implicitHeight: 28
    implicitWidth: Math.ceil(implicitContentWidth) + 46
    implicitContentWidthPolicy: Basic.ComboBox.WidestTextWhenCompleted
    hoverEnabled: true
    leftPadding: 9
    rightPadding: 28
    topPadding: 0
    bottomPadding: 0
    Keys.forwardTo: [navigation]
    ChoiceNavigation {
        id: navigation
        popupVisible: choice.popup?.visible ?? false
        popupContent: choice.popup?.contentItem ?? null
        currentIndex: choice.currentIndex
        highlightedIndex: choice.highlightedIndex
    }
    contentItem: ScreenLabel {
        text: choice.displayText
        font: choice.font
        color: choice.colors[choice.enabled ? "control.foreground.default" : "control.foreground.disabled"]
        originRoot: choice.originRoot
        rootOrigin: choice.rootOrigin
        clipGlyphs: true
        backgroundColor: Qt.tint(choice.underlyingColor, choice.fill)
    }
    indicator: ScreenPixmapIcon {
        visible: choice.showIndicator
        x: choice.width - width - 7
        y: Math.round((choice.height - height) / 2)
        width: 16
        height: 16
        originRoot: choice.originRoot
        rootOrigin: choice.rootOrigin
        glyph: "chevron_down_16_regular"
        tint: choice.colors["control.foreground.default"]
        nativeSvg: true
    }
    background: ScreenControlShape {
        radius: 4
        fill: choice.fill
        stroke: choice.colors[choice.visualFocus ? "accent.default" : "control.border.default"]
        originRoot: choice.originRoot
        rootOrigin: choice.rootOrigin
    }
    delegate: Basic.ItemDelegate {
        id: option
        required property int index
        required property var modelData
        readonly property bool selected: index === navigation.displayedIndex
        readonly property color fill: selected ? choice.colors["selection.fill"]
                                      : enabled && hovered
                                      ? choice.colors["control.fill.hover"] : "transparent"
        width: choice.popup.availableWidth
        height: choice.optionMetrics.rowHeight
        leftPadding: choice.optionMetrics.labelInset
        rightPadding: leftPadding
        text: choice.textRole ? modelData[choice.textRole] : modelData
        enabled: index !== choice.excludedIndex && (!choice.enabledRole || modelData[choice.enabledRole])
        hoverEnabled: true
        font: choice.font
        highlighted: choice.highlightedIndex === index
        contentItem: Text {
            id: optionLabel
            text: option.text
            font: option.font
            color: choice.colors[!option.enabled ? "control.foreground.disabled"
                                 : option.selected ? "accent.default" : "text.primary"]
            verticalAlignment: Text.AlignVCenter
            renderType: Text.NativeRendering
        }
        background: Rectangle {
            color: option.fill
            radius: 4
        }
    }
    popup: Basic.Popup {
        id: choicePopup
        y: choice.height
        implicitWidth: choice.width
        width: implicitWidth
        readonly property int visibleRows: choice.optionMetrics.menuStyle ? choice.count : Math.min(10, choice.count)
        implicitHeight: Math.min(choice.maximumPopupHeight, visibleRows * choice.optionMetrics.rowHeight + 2 * padding)
        height: implicitHeight
        padding: 4
        margins: 8
        function placement(): point {
            const point = PopupWindowStyle.below(choice, Qt.size(width, height))
            return Qt.point(point.x, point.y + (point.y >= choice.height ? -1 : 1))
        }
        onAboutToShow: if (popupType === Basic.Popup.Window) {
            const point = placement()
            x = point.x
            y = point.y
        }
        onOpened: {
            contentItem.forceLayout()
            if (!choice.optionMetrics.menuStyle)
                contentItem.positionViewAtBeginning()
            if (choice.highlightedIndex >= 0)
                contentItem.positionViewAtIndex(choice.highlightedIndex, ListView.Contain)
        }
        background: PopupSurface {
            popup: choicePopup
            initialPosition: Window.window && choicePopup.popupType === Basic.Popup.Window
                           ? choice.mapToGlobal(choicePopup.placement()) : null
            color: choice.colors["surface.popup"]
            outline: choice.colors["control.border.default"]
        }
        contentItem: ListView {
            id: options
            clip: true
            implicitHeight: contentHeight
            model: choice.popup.visible ? choice.delegateModel : null
            currentIndex: choice.highlightedIndex
            highlightMoveDuration: 0
            ViewportOverlayBar {
                viewport: options
                geometryHost: options.parent
                menuColors: choice.colors
            }
        }
    }
}
