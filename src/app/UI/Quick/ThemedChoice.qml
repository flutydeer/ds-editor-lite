pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Basic.ComboBox {
    id: choice
    required property var colors
    required property Item originRoot
    property point rootOrigin: Qt.point(0, 0)
    property color underlyingColor: colors["surface.panel"]
    property bool showIndicator: true
    property int excludedIndex: -1
    property alias popupType: choicePopup.popupType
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
        width: choice.popup.availableWidth
        height: Math.max(24, optionLabel.implicitHeight + 8)
        text: modelData
        enabled: index !== choice.excludedIndex
        font: choice.font
        highlighted: choice.highlightedIndex === index
        contentItem: Text {
            id: optionLabel
            text: option.text
            font: option.font
            color: choice.colors[!option.enabled ? "control.foreground.disabled"
                                 : choice.currentIndex === option.index ? "text.accent" : "text.primary"]
            verticalAlignment: Text.AlignVCenter
            renderType: Text.NativeRendering
        }
        background: Rectangle {
            color: option.highlighted ? choice.colors["control.fill.hover"] : "transparent"
            radius: 4
        }
    }
    popup: Basic.Popup {
        id: choicePopup
        y: choice.height
        width: choice.width
        height: Math.min(choice.maximumPopupHeight, contentItem.implicitHeight + 2 * padding)
        padding: 4
        margins: 8
        background: Rectangle {
            radius: 6
            color: choice.colors["surface.popup"]
            border.color: choice.colors["control.border.default"]
        }
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: choice.popup.visible ? choice.delegateModel : null
            currentIndex: choice.highlightedIndex
            highlightMoveDuration: 0
            Basic.ScrollBar.vertical: Basic.ScrollBar {}
        }
    }
}
