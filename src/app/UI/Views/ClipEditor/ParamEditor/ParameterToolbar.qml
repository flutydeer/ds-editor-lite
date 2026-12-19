pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.ClipTools
import DsEditor.Controls

Item {
    id: strip
    required property QtObject controller
    clip: true

    PixelAlignedRect {
        anchors.fill: parent
        color: Theme.surfacePanel
    }
    PixelAlignedRect {
        edge: Qt.TopEdge
        width: parent.width
        height: 1
        color: Theme.borderSubtle
    }

    component LayerIcon: EditorIcon {
        id: layer
        required property string title
        width: 24
        height: 24
        tint: Theme.textSecondary
        Accessible.ignored: true
        HoverHandler {
            onHoveredChanged: strip.controller.showHint(hovered ? layer.title : "", layer)
        }
    }

    component Selector: ChoiceControl {
        id: control
        Window.onWindowChanged: if (popup.visible) popup.close()
        required property string title
        height: 24
        leftPadding: 8
        font: strip.controller.controlFont
        wheelEnabled: true
        textRole: "text"
        valueRole: "value"
        Accessible.name: title
        function prewarmPopups() {
            if (!control.visible || !control.Window.window || control.count <= 0 ||
                choices.prewarming || choices.prewarmed)
                return
            const rendered = PopupWindowStyle.warmUpPopup(choices, null)
            choices.prewarmed = rendered
        }
        background: Rectangle {
            color: "transparent"
            border.color: control.visualFocus ? Theme.accentDefault : "transparent"
            border.width: 1
            radius: 4
        }
        contentItem: ThemedLabel {
            text: control.displayText
            font: control.font
            color: control.hovered ? Theme.textEmphasis : Theme.textSecondary
        }
        indicator: EditorIcon {
            x: control.width - 28
            width: 28
            height: control.height
            tint: control.hovered ? Theme.textEmphasis : Theme.textSecondary
            glyph: "chevron_down_16_regular"
        }
        delegate: ChoiceOption {
            id: option
            selector: control
            pointerOver: pointer.hovered
            height: strip.controller.choiceMetrics.rowHeight
            leftPadding: strip.controller.choiceMetrics.labelInset
            topPadding: strip.controller.optionTextTop
            bottomPadding: 4
            hoverEnabled: false
            HoverHandler { id: pointer }
            contentItem: ThemedLabel {
                text: option.text
                font: strip.controller.controlFont
                verticalAlignment: Qt.AlignTop
                color: !option.selected && option.pointerOver
                       ? Theme.textEmphasis : option.foreground
            }
            background: ControlSurface {
                fill: option.fill
            }
        }
        popup: Basic.Popup {
            property bool prewarming: false
            property bool prewarmed: false
            y: control.height - 1
            width: control.width
            implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, Screen.height - 16)
            padding: PopupWindowStyle.usesNativeFrame(Theme.surfacePopup) ? 4 : 5
            onPaddingChanged: if (visible) place()
            margins: 0
            popupType: Basic.Popup.Window
            id: choices
            function place() {
                const frame = PopupWindowStyle.placeChoice(control, control.count,
                    padding, strip.controller.choiceMetrics)
                if (!frame.width || !frame.height) return
                x = frame.x
                y = frame.y
                width = frame.width
                height = frame.height
            }
            onAboutToShow: {
                if (!PopupWindowStyle.isWarmingUp())
                    strip.controller.openSelectorPopup(control)
                place()
            }
            Connections {
                target: strip.controller
                enabled: choices.visible
                function onMetricsChanged() { choices.place() }
            }
            contentItem: ChoiceList {
                id: options
                selector: control
                Window.onWindowChanged: strip.controller.bindPopupWindow(options)
                highlightRangeMode: ListView.ApplyRange
                boundsBehavior: Flickable.StopAtBounds
            }
            background: PopupSurface {
                popup: choices
                profile: PopupWindowStyle.ParameterSelector
                initialPosition: control.mapToGlobal(choices.x, choices.y)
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
        horizontalPadding: 0
        hoverEnabled: true
        Accessible.name: text
        contentItem: EditorIcon {
            glyph: tool.glyph
            side: tool.side
            tint: !tool.enabled ? Theme.iconDisabled : tool.checked
                  ? Theme.accentDefault : !tool.checkable && tool.hovered
                  ? Theme.textEmphasis : Theme.iconPrimary
        }
        background: ControlSurface {
            focusColor: tool.visualFocus ? Theme.accentDefault : "transparent"
            underlay: tool.checkable && tool.hovered ? Theme.controlFillHover : "transparent"
            fill: !tool.checkable ? "transparent" : tool.checked
                   ? (tool.hovered ? Theme.selectionHoverFill : Theme.selectionFill)
                   : tool.down ? Theme.controlFillPressed
                   : tool.hovered ? Theme.controlFillHover : "transparent"
        }
        onHoveredChanged: strip.controller.showHint(hovered ? text : "", tool)
        onPressed: strip.controller.showHint("", null)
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
        font: strip.controller.controlFont
        height: 24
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
            model: strip.controller.foregroundChoices
            currentValue: strip.controller.foreground
            onActivated: index => strip.controller.chooseForeground(model[index])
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
            model: strip.controller.backgroundChoices
            currentValue: strip.controller.background
            onActivated: index => strip.controller.chooseBackground(model[index])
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
            IconButton {
                objectName: "btnPrevKeyframe"
                visible: strip.controller.hasDynamic
                glyph: "arrow_previous_16_regular"
                text: qsTranslate("SpeakerMixToolBarView", "Previous keyframe")
                onClicked: strip.controller.previousKeyframe()
            }
            IconButton {
                objectName: "btnNextKeyframe"
                visible: strip.controller.hasDynamic
                glyph: "arrow_next_16_regular"
                text: qsTranslate("SpeakerMixToolBarView", "Next keyframe")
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
                            ControlSurface {
                                anchors.centerIn: parent
                                width: 12
                                height: 12
                                fill: speaker.modelData.color
                                radius: width / 2
                            }
                        }
                        ThemedLabel {
                            clip: true
                            width: implicitWidth
                            height: 24
                            text: speaker.modelData.name
                            font: strip.controller.controlFont
                            color: Theme.textPrimary
                            Accessible.role: Accessible.StaticText
                            Accessible.name: text
                        }
                    }
                }
            }
        }
    }
}
