pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    required property var colors
    required property font controlFont
    property point renderOrigin
    property bool externalScene
    readonly property point windowOrigin: externalScene
        ? Geometry.screenOrigin(strip, null, renderOrigin) : renderOrigin
    property var foregroundNames: []
    property var backgroundNames: []
    property int foregroundWidth
    property int backgroundWidth
    property int optionHeight: 24
    property int optionTextTop: 4
    property int optionPadding: 7
    property bool systemPopupBorder: false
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
    signal popupOpening(Item selector)
    clip: true

    Rectangle {
        anchors.fill: parent
        color: strip.colors["surface.panel"]
    }
    ScreenControlShape {
        width: parent.width
        height: 1
        originRoot: strip
        rootOrigin: strip.windowOrigin
        radius: 0
        fill: strip.colors["border.subtle"]
    }

    component Glyph: Item {
        id: cell
        required property string glyph
        required property color tint
        property int side: 16
        property string sampling
        readonly property point cellOrigin: Geometry.screenOrigin(cell, strip, strip.windowOrigin)
        Image {
            width: cell.side
            height: cell.side
            readonly property real dpr: Screen.devicePixelRatio
            readonly property real originX: cell.cellOrigin.x
            readonly property real originY: cell.cellOrigin.y
            x: (Math.round((originX + (cell.width - width) / 2) * dpr)
                - Math.round(strip.windowOrigin.x * dpr)) / dpr - (originX - strip.windowOrigin.x)
            y: (Math.round((originY + (cell.height - height) / 2) * dpr)
                - Math.round(strip.windowOrigin.y * dpr)) / dpr - (originY - strip.windowOrigin.y)
            source: "image://editor-icons/" + cell.glyph + "/" + cell.side + "/"
                    + cell.tint.toString().slice(1) + "/" + dpr + (cell.sampling ? "/" + cell.sampling : "")
            smooth: false
        }
    }

    component LayerIcon: Glyph {
        id: layer
        required property string title
        width: 24
        height: 24
        tint: strip.colors["text.secondary"]
        sampling: "label"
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
        contentItem: ScreenLabel {
            text: control.displayText
            font: control.font
            color: control.hovered ? strip.colors["text.emphasis"] : strip.colors["text.secondary"]
            backgroundColor: strip.colors["surface.panel"]
            originRoot: strip
            rootOrigin: strip.windowOrigin
        }
        indicator: Glyph {
            x: control.width - 28
            width: 28
            height: control.height
            tint: control.hovered ? strip.colors["text.emphasis"] : strip.colors["text.secondary"]
            glyph: "chevron_down_16_regular"
            sampling: "svg"
        }
        delegate: Basic.ItemDelegate {
            id: option
            required property int index
            required property string modelData
            readonly property Item surfaceRoot: Window.window ? Window.window.contentItem : null
            readonly property point surfaceOrigin: Window.window === strip.Window.window
                                                   ? strip.renderOrigin : Qt.point(0, 0)
            readonly property bool pointerOver: pointer.hovered
            readonly property color fill: highlighted ? strip.colors["selection.fill"] : pointerOver
                                         ? strip.colors["control.fill.hover"] : "transparent"
            width: ListView.view.width
            height: strip.optionHeight
            leftPadding: strip.optionPadding
            rightPadding: strip.optionPadding
            topPadding: strip.optionTextTop
            bottomPadding: 4
            highlighted: control.highlightedIndex === index
            hoverEnabled: false
            text: modelData
            HoverHandler { id: pointer }
            contentItem: ScreenLabel {
                text: option.text
                font: strip.controlFont
                verticalAlignment: Qt.AlignTop
                backgroundColor: Qt.tint(strip.colors["surface.popup"], option.fill)
                originRoot: option.surfaceRoot
                rootOrigin: option.surfaceOrigin
                color: option.highlighted
                       ? strip.colors["accent.default"] : option.pointerOver
                       ? strip.colors["text.emphasis"] : strip.colors["text.primary"]
            }
            background: ScreenControlShape {
                originRoot: option.surfaceRoot
                rootOrigin: option.surfaceOrigin
                fill: option.fill
            }
        }
        popup: Basic.Popup {
            y: control.height - 1
            width: control.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, Screen.height - 16)
            padding: strip.systemPopupBorder ? 4 : 5
            margins: 0
            popupType: Basic.Popup.Window
            onAboutToShow: strip.popupOpening(control)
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
            background: ScreenControlShape {
                radius: 6
                fill: strip.colors["surface.popup"]
                stroke: strip.systemPopupBorder ? "transparent" : strip.colors["control.border.default"]
                originRoot: Window.window ? Window.window.contentItem : null
                rootOrigin: Window.window === strip.Window.window ? strip.renderOrigin : Qt.point(0, 0)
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
        background: ScreenControlShape {
            originRoot: strip
            rootOrigin: strip.windowOrigin
            focusColor: tool.visualFocus ? strip.colors["accent.default"] : "transparent"
            underlay: tool.checkable && tool.hovered ? strip.colors["control.fill.hover"] : "transparent"
            fill: !tool.checkable ? "transparent" : tool.checked
                   ? (tool.hovered ? strip.colors["selection.hoverFill"] : strip.colors["selection.fill"])
                   : tool.down ? strip.colors["control.fill.pressed"]
                   : tool.hovered ? strip.colors["control.fill.hover"] : "transparent"
        }
        onHoveredChanged: strip.hintRequested(hovered ? text : "")
        onPressed: strip.hintRequested("")
    }

    component MixButton: ParameterTextButton {
        colors: strip.colors
        font: strip.controlFont
        height: 24
        originRoot: strip
        rootOrigin: strip.windowOrigin
        underlyingColor: strip.colors["surface.panel"]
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
            MixButton {
                objectName: "btnDynamicMixBypassToggle"
                visible: strip.hasDynamic
                checkable: true
                checked: strip.bypassed
                text: strip.bypassed ? qsTranslate("SpeakerMixToolBarView", "Cancel Bypass")
                                     : qsTranslate("SpeakerMixToolBarView", "Bypass")
                onClicked: checked ? strip.bypassRequested() : strip.resumeRequested()
            }
            MixButton {
                objectName: "btnStopDynamicMix"
                visible: strip.hasDynamic
                text: qsTranslate("SpeakerMixToolBarView", "Stop Dynamic...")
                onClicked: strip.stopRequested()
            }
            Item { width: 4; height: 1 }
            MixButton {
                objectName: "btnPrevKeyframe"
                visible: strip.hasDynamic
                flat: true
                width: 24
                text: "\u25C0"
                Accessible.name: qsTranslate("SpeakerMixToolBarView", "Previous keyframe")
                onClicked: strip.previousRequested()
            }
            MixButton {
                objectName: "btnNextKeyframe"
                visible: strip.hasDynamic
                flat: true
                width: 24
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
                            ScreenControlShape {
                                anchors.centerIn: parent
                                width: 12
                                height: 12
                                fill: speaker.modelData.color
                                circle: true
                                originRoot: strip
                                rootOrigin: strip.windowOrigin
                            }
                        }
                        ScreenLabel {
                            clipGlyphs: true
                            width: implicitWidth
                            height: 24
                            text: speaker.modelData.name
                            font: strip.controlFont
                            color: strip.colors["text.primary"]
                            backgroundColor: strip.colors["surface.panel"]
                            originRoot: strip
                            rootOrigin: strip.windowOrigin
                            Accessible.role: Accessible.StaticText
                            Accessible.name: text
                        }
                    }
                }
            }
        }
    }
}
