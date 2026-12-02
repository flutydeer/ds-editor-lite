pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic

Item {
    id: strip
    required property var colors
    required property font controlFont
    property point windowOrigin
    property var foregroundNames: []
    property var backgroundNames: []
    property int foregroundWidth
    property int backgroundWidth
    property int foregroundIndex
    property int backgroundIndex
    property int modeIndex
    property var availableModes: []
    property bool mixMode
    property bool hasDynamic
    property bool bypassed
    property var speakers: []
    signal foregroundRequested(int index)
    signal backgroundRequested(int index)
    signal editModeRequested(int mode)
    signal swapRequested()
    signal previousRequested()
    signal nextRequested()
    signal bypassRequested()
    signal resumeRequested()
    signal stopRequested()
    signal hintRequested(string text)
    signal popupWindowAvailable(Item content)
    clip: true

    Rectangle {
        anchors.fill: parent
        color: strip.colors["surface.panel"]
    }
    Rectangle {
        width: parent.width
        height: 1
        color: strip.colors["border.subtle"]
    }

    component Glyph: Item {
        id: cell
        required property string glyph
        required property color tint
        property int side: 16
        readonly property point cellOrigin: {
            let px = 0
            let py = 0
            for (let item = cell; item && item !== strip; item = item.parent) {
                px += item.x
                py += item.y
            }
            return Qt.point(px, py)
        }
        Image {
            width: cell.side
            height: cell.side
            readonly property real dpr: Screen.devicePixelRatio
            readonly property real originX: strip.windowOrigin.x + cell.cellOrigin.x
            readonly property real originY: strip.windowOrigin.y + cell.cellOrigin.y
            x: Math.round((originX + (cell.width - width) / 2) * dpr) / dpr - originX
            y: Math.round((originY + (cell.height - height) / 2) * dpr) / dpr - originY
            source: "image://editor-icons/" + cell.glyph + "/" + cell.side + "/"
                    + cell.tint.toString().slice(1) + "/" + dpr
            smooth: false
        }
    }

    component LayerIcon: Glyph {
        id: layer
        required property string title
        width: 24
        height: 24
        tint: strip.colors["text.secondary"]
        Accessible.ignored: true
        HoverHandler {
            onHoveredChanged: strip.hintRequested(hovered ? layer.title : "")
        }
    }

    component Selector: Basic.ComboBox {
        id: control
        required property string title
        height: 24
        leftPadding: 8
        rightPadding: 28
        topPadding: 0
        bottomPadding: 0
        font: strip.controlFont
        hoverEnabled: true
        wheelEnabled: true
        Accessible.name: title
        background: Rectangle {
            color: "transparent"
            border.color: control.visualFocus ? strip.colors["accent.default"] : "transparent"
            border.width: 1
            radius: 4
        }
        contentItem: Text {
            text: control.displayText
            font: control.font
            topPadding: 2
            color: control.hovered ? strip.colors["text.emphasis"] : strip.colors["text.secondary"]
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            renderType: Text.NativeRendering
        }
        indicator: Glyph {
            x: control.width - 28
            width: 28
            height: control.height
            tint: control.hovered ? strip.colors["text.emphasis"] : strip.colors["text.secondary"]
            glyph: "chevron_down_16_regular"
        }
        delegate: Basic.ItemDelegate {
            id: option
            required property int index
            required property string modelData
            width: ListView.view.width
            height: Math.ceil(implicitContentHeight) + 8
            leftPadding: 4
            rightPadding: 4
            topPadding: 0
            bottomPadding: 0
            highlighted: control.highlightedIndex === index
            hoverEnabled: true
            text: modelData
            contentItem: Text {
                text: option.text
                font: strip.controlFont
                verticalAlignment: Text.AlignVCenter
                color: option.highlighted || control.currentIndex === option.index
                       ? strip.colors["accent.default"] : option.hovered
                       ? strip.colors["text.emphasis"] : strip.colors["text.primary"]
                renderType: Text.NativeRendering
            }
            background: Rectangle {
                radius: 4
                color: option.highlighted ? strip.colors["selection.fill"] : option.hovered
                       ? strip.colors["control.fill.hover"] : "transparent"
            }
        }
        popup: Basic.Popup {
            y: control.height
            width: control.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, Screen.height - 16)
            padding: 4
            margins: 4
            popupType: Basic.Popup.Window
            contentItem: ListView {
                id: options
                Window.onWindowChanged: strip.popupWindowAvailable(options)
                clip: true
                implicitHeight: contentHeight
                model: control.popup.visible ? control.delegateModel : null
                currentIndex: control.highlightedIndex
                highlightRangeMode: ListView.ApplyRange
                boundsBehavior: Flickable.StopAtBounds
                Basic.ScrollBar.vertical: Basic.ScrollBar {}
            }
            background: Rectangle {
                radius: 6
                color: strip.colors["surface.popup"]
                border.color: strip.colors["control.border.default"]
            }
        }
    }

    component IconButton: Basic.Button {
        id: tool
        required property string glyph
        property int side: 16
        width: 24
        height: 24
        padding: 0
        hoverEnabled: true
        Accessible.name: text
        contentItem: Glyph {
            glyph: tool.glyph
            side: tool.side
            tint: !tool.enabled ? strip.colors["icon.disabled"] : tool.checked
                  ? strip.colors["accent.default"] : !tool.checkable && tool.hovered
                  ? strip.colors["text.emphasis"] : strip.colors["icon.primary"]
        }
        background: Rectangle {
            radius: 4
            border.color: tool.visualFocus ? strip.colors["accent.default"] : "transparent"
            border.width: 1
            color: !tool.checkable ? "transparent" : tool.checked
                   ? (tool.hovered ? strip.colors["selection.hoverFill"] : strip.colors["selection.fill"])
                   : tool.down ? strip.colors["control.fill.pressed"]
                   : tool.hovered ? strip.colors["control.fill.hover"] : "transparent"
        }
        onHoveredChanged: strip.hintRequested(hovered ? text : "")
        onPressed: strip.hintRequested("")
    }

    Row {
        x: 72
        y: Math.floor((strip.height - height) / 2)
        height: 24
        spacing: 4
        LayerIcon {
            objectName: "lbForegroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Foreground")
            glyph: "edit_16_regular"
        }
        Selector {
            objectName: "cbForegroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Foreground")
            width: strip.foregroundWidth
            model: strip.foregroundNames
            currentIndex: strip.foregroundIndex
            onActivated: index => strip.foregroundRequested(index)
        }
        IconButton {
            objectName: "btnSwap"
            glyph: "arrow_swap_20_regular"
            side: 20
            text: qsTranslate("ParamEditorToolBarView", "Swap")
            onClicked: strip.swapRequested()
        }
        LayerIcon {
            objectName: "lbBackgroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Background")
            glyph: "eye_16_regular"
        }
        Selector {
            objectName: "cbBackgroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Background")
            width: strip.backgroundWidth
            model: strip.backgroundNames
            currentIndex: strip.backgroundIndex
            onActivated: index => strip.backgroundRequested(index)
        }
        Row {
            visible: !strip.mixMode
            spacing: 4
            Repeater {
                model: [
                    ["btnParamDraw", "edit_24_filled", qsTranslate("ParamEditToolBarView", "Draw")],
                    ["btnParamErase", "eraser_24_filled", qsTranslate("ParamEditToolBarView", "Erase")],
                    ["btnParamTrace", "brush_24_filled", qsTranslate("ParamEditToolBarView", "Trace")],
                    ["btnParamShape", "param_shape_24_filled", qsTranslate("ParamEditToolBarView", "Shape")],
                    ["btnParamScale", "param_scale_24_filled", qsTranslate("ParamEditToolBarView", "Scale")],
                    ["btnParamAnchor", "pitch_anchor_24_filled", qsTranslate("ParamEditToolBarView", "Anchor")]
                ]
                delegate: IconButton {
                    required property var modelData
                    required property int index
                    objectName: modelData[0]
                    glyph: modelData[1]
                    text: modelData[2]
                    checkable: true
                    autoExclusive: true
                    checked: strip.modeIndex === index
                    visible: strip.availableModes.indexOf(index) !== -1
                    onClicked: strip.editModeRequested(index)
                }
            }
        }
        Row {
            visible: strip.mixMode
            spacing: 4
            ParameterTextButton {
                objectName: "btnDynamicMixBypassToggle"
                visible: strip.hasDynamic
                colors: strip.colors
                font: strip.controlFont
                height: 24
                checkable: true
                checked: strip.bypassed
                text: strip.bypassed ? qsTranslate("SpeakerMixToolBarView", "Cancel Bypass")
                                     : qsTranslate("SpeakerMixToolBarView", "Bypass")
                onClicked: checked ? strip.bypassRequested() : strip.resumeRequested()
            }
            ParameterTextButton {
                objectName: "btnStopDynamicMix"
                visible: strip.hasDynamic
                colors: strip.colors
                font: strip.controlFont
                height: 24
                text: qsTranslate("SpeakerMixToolBarView", "Stop Dynamic...")
                onClicked: strip.stopRequested()
            }
            Item { width: 4; height: 1 }
            ParameterTextButton {
                objectName: "btnPrevKeyframe"
                visible: strip.hasDynamic
                colors: strip.colors
                font: strip.controlFont
                flat: true
                width: 24
                height: 24
                text: "\u25C0"
                Accessible.name: qsTranslate("SpeakerMixToolBarView", "Previous keyframe")
                onClicked: strip.previousRequested()
            }
            ParameterTextButton {
                objectName: "btnNextKeyframe"
                visible: strip.hasDynamic
                colors: strip.colors
                font: strip.controlFont
                flat: true
                width: 24
                height: 24
                text: "\u25B6"
                Accessible.name: qsTranslate("SpeakerMixToolBarView", "Next keyframe")
                onClicked: strip.nextRequested()
            }
            Item { width: 4; height: 1 }
            Row {
                spacing: 8
                Repeater {
                    model: strip.speakers
                    delegate: Row {
                        id: speaker
                        required property var modelData
                        spacing: 4
                        Item {
                            width: 24
                            height: 24
                            Rectangle {
                                anchors.centerIn: parent
                                width: 12
                                height: 12
                                radius: 6
                                color: speaker.modelData.color
                            }
                        }
                        Text {
                            width: Math.ceil(implicitWidth)
                            height: 24
                            text: speaker.modelData.name
                            topPadding: 2
                            font: strip.controlFont
                            color: strip.colors["text.primary"]
                            verticalAlignment: Text.AlignVCenter
                            renderType: Text.NativeRendering
                        }
                    }
                }
            }
        }
    }
}
