pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import DsEditor.ClipTools
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    required property QtObject controller
    readonly property var colors: controller.colors
    readonly property point windowOrigin: Geometry.screenOrigin(strip, null, Qt.point(0, 0))
    signal hintRequested(string text, Item source)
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
        PixelAlignedImage {
            width: cell.side
            height: cell.side
            readonly property real dpr: Screen.devicePixelRatio
            originRoot: strip
            rootOrigin: strip.windowOrigin
            x: (cell.width - width) / 2
            y: (cell.height - height) / 2
            source: "image://editor-icons/" + cell.glyph + "/" + cell.side + "/"
                    + cell.tint.toString().slice(1) + "/" + dpr + (cell.sampling ? "/" + cell.sampling : "")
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
            onHoveredChanged: strip.hintRequested(hovered ? layer.title : "", layer)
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
        font: strip.controller.controlFont
        hoverEnabled: true
        wheelEnabled: true
        Accessible.name: title
        Keys.forwardTo: [navigation]
        ChoiceNavigation {
            id: navigation
            popupVisible: control.popup.visible
            popupContent: options
            currentIndex: control.currentIndex
            highlightedIndex: control.highlightedIndex
        }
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
            readonly property bool selected: index === navigation.displayedIndex
            readonly property bool pointerOver: pointer.hovered
            readonly property color fill: selected ? strip.colors["selection.fill"]
                                         : pointerOver ? strip.colors["control.fill.hover"]
                                         : "transparent"
            width: ListView.view.width
            height: strip.controller.optionHeight
            leftPadding: strip.controller.optionPadding
            rightPadding: strip.controller.optionPadding
            topPadding: strip.controller.optionTextTop
            bottomPadding: 4
            highlighted: control.highlightedIndex === index
            hoverEnabled: false
            text: modelData
            HoverHandler { id: pointer }
            contentItem: ScreenLabel {
                text: option.text
                font: strip.controller.controlFont
                verticalAlignment: Qt.AlignTop
                backgroundColor: Qt.tint(strip.colors["surface.popup"], option.fill)
                originRoot: option.surfaceRoot
                rootOrigin: Qt.point(0, 0)
                color: option.selected
                       ? strip.colors["accent.default"] : option.pointerOver
                       ? strip.colors["text.emphasis"] : strip.colors["text.primary"]
            }
            background: ScreenControlShape {
                originRoot: option.surfaceRoot
                rootOrigin: Qt.point(0, 0)
                fill: option.fill
            }
        }
        popup: Basic.Popup {
            y: control.height - 1
            width: control.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, Screen.height - 16)
            padding: strip.controller.systemPopupBorder ? 4 : 5
            margins: 0
            popupType: Basic.Popup.Window
            onAboutToShow: strip.controller.openSelectorPopup(control)
            contentItem: ListView {
                id: options
                Window.onWindowChanged: strip.controller.bindPopupWindow(options)
                clip: true
                implicitHeight: contentHeight
                model: control.popup.visible ? control.delegateModel : null
                currentIndex: control.highlightedIndex
                highlightRangeMode: ListView.ApplyRange
                boundsBehavior: Flickable.StopAtBounds
                ViewportOverlayBar {
                    viewport: options
                    geometryHost: options.parent
                    menuColors: strip.colors
                }
            }
            background: ScreenControlShape {
                radius: 6
                fill: strip.colors["surface.popup"]
                stroke: strip.controller.systemPopupBorder ? "transparent" : strip.colors["control.border.default"]
                originRoot: Window.window ? Window.window.contentItem : null
                rootOrigin: Qt.point(0, 0)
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
        onHoveredChanged: strip.hintRequested(hovered ? text : "", tool)
        onPressed: strip.hintRequested("", null)
    }

    component ModeButton: IconButton {
        required property int mode
        checkable: true
        autoExclusive: true
        checked: strip.controller.currentMode === mode
        visible: strip.controller.availableModes.includes(mode)
        onClicked: strip.controller.chooseEditMode(mode)
    }

    component MixButton: ParameterTextButton {
        colors: strip.colors
        font: strip.controller.controlFont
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
            width: strip.controller.foregroundWidth
            model: strip.controller.foregroundNames
            currentIndex: strip.controller.foregroundIndex
            onActivated: index => strip.controller.chooseForeground(index)
        }
        IconButton {
            objectName: "btnSwap"
            glyph: "arrow_swap_20_regular"
            side: 20
            text: qsTranslate("ParamEditorToolBarView", "Swap")
            onClicked: strip.controller.swapParameters()
        }
        LayerIcon {
            objectName: "lbBackgroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Background")
            glyph: "eye_16_regular"
        }
        Selector {
            objectName: "cbBackgroundParam"
            title: qsTranslate("ParamEditorToolBarView", "Background")
            width: strip.controller.backgroundWidth
            model: strip.controller.backgroundNames
            currentIndex: strip.controller.backgroundIndex
            onActivated: index => strip.controller.chooseBackground(index)
        }
        Row {
            visible: !strip.controller.mixMode
            spacing: 4
            ModeButton {
                mode: ParameterMode.Draw
                objectName: "btnParamDraw"
                glyph: "edit_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Draw")
            }
            ModeButton {
                mode: ParameterMode.Erase
                objectName: "btnParamErase"
                glyph: "eraser_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Erase")
            }
            ModeButton {
                mode: ParameterMode.Trace
                objectName: "btnParamTrace"
                glyph: "brush_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Trace")
            }
            ModeButton {
                mode: ParameterMode.Shape
                objectName: "btnParamShape"
                glyph: "param_shape_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Shape")
            }
            ModeButton {
                mode: ParameterMode.Scale
                objectName: "btnParamScale"
                glyph: "param_scale_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Scale")
            }
            ModeButton {
                mode: ParameterMode.Anchor
                objectName: "btnParamAnchor"
                glyph: "pitch_anchor_24_filled"
                text: qsTranslate("ParamEditToolBarView", "Anchor")
            }
        }
        Row {
            visible: strip.controller.mixMode
            spacing: 4
            MixButton {
                objectName: "btnDynamicMixBypassToggle"
                visible: strip.controller.hasDynamic
                checkable: true
                checked: strip.controller.bypassed
                text: strip.controller.bypassed ? qsTranslate("SpeakerMixToolBarView", "Cancel Bypass")
                                     : qsTranslate("SpeakerMixToolBarView", "Bypass")
                onClicked: checked ? strip.controller.bypassDynamicMix() : strip.controller.resumeDynamicMix()
            }
            MixButton {
                objectName: "btnStopDynamicMix"
                visible: strip.controller.hasDynamic
                text: qsTranslate("SpeakerMixToolBarView", "Stop Dynamic...")
                onClicked: strip.controller.stopDynamicMix()
            }
            Item { width: 4; height: 1 }
            MixButton {
                objectName: "btnPrevKeyframe"
                visible: strip.controller.hasDynamic
                flat: true
                width: 24
                text: "\u25C0"
                Accessible.name: qsTranslate("SpeakerMixToolBarView", "Previous keyframe")
                onClicked: strip.controller.previousKeyframe()
            }
            MixButton {
                objectName: "btnNextKeyframe"
                visible: strip.controller.hasDynamic
                flat: true
                width: 24
                text: "\u25B6"
                Accessible.name: qsTranslate("SpeakerMixToolBarView", "Next keyframe")
                onClicked: strip.controller.nextKeyframe()
            }
            Item { width: 4; height: 1 }
            Row {
                spacing: 8
                Repeater {
                    model: strip.controller.speakers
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
                            font: strip.controller.controlFont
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
