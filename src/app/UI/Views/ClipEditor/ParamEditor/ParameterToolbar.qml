pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/EditorIcons.js" as Icons
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.ClipTools
import DsEditor.Controls
import "ScreenGeometry.js" as Geometry

Item {
    id: strip
    required property QtObject controller
    readonly property point windowOrigin: Geometry.screenOrigin(strip, null, Qt.point(0, 0))
    clip: true

    Rectangle {
        anchors.fill: parent
        color: Theme.surfacePanel
    }
    ScreenControlShape {
        width: parent.width
        height: 1
        originRoot: strip
        rootOrigin: strip.windowOrigin
        radius: 0
        fill: Theme.borderSubtle
    }

    component Glyph: Item {
        id: cell
        required property string glyph
        required property color tint
        property int side: 16
        property var iconSource: Icons.source
        PixelAlignedImage {
            width: cell.side
            height: cell.side
            readonly property real dpr: Screen.devicePixelRatio
            originRoot: strip
            rootOrigin: strip.windowOrigin
            x: (cell.width - width) / 2
            y: (cell.height - height) / 2
            source: cell.iconSource(cell.glyph, cell.tint, dpr, cell.side)
        }
    }

    component LayerIcon: Glyph {
        id: layer
        required property string title
        width: 24
        height: 24
        tint: Theme.textSecondary
        iconSource: Icons.label
        Accessible.ignored: true
        HoverHandler {
            onHoveredChanged: strip.controller.showHint(hovered ? layer.title : "", layer)
        }
    }

    component Selector: Basic.ComboBox {
        id: control
        Window.onWindowChanged: if (popup.visible) popup.close()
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
            border.color: control.visualFocus ? Theme.accentDefault : "transparent"
            border.width: 1
            radius: 4
        }
        contentItem: ScreenLabel {
            text: control.displayText
            font: control.font
            color: control.hovered ? Theme.textEmphasis : Theme.textSecondary
            backgroundColor: Theme.surfacePanel
            originRoot: strip
            rootOrigin: strip.windowOrigin
        }
        indicator: Glyph {
            x: control.width - 28
            width: 28
            height: control.height
            tint: control.hovered ? Theme.textEmphasis : Theme.textSecondary
            glyph: "chevron_down_16_regular"
            iconSource: Icons.svg
        }
        delegate: Basic.ItemDelegate {
            id: option
            required property int index
            required property string modelData
            readonly property Item surfaceRoot: Window.window ? Window.window.contentItem : null
            readonly property bool selected: index === navigation.displayedIndex
            readonly property bool pointerOver: pointer.hovered
            readonly property color fill: selected ? Theme.selectionFill
                                         : pointerOver ? Theme.controlFillHover
                                         : "transparent"
            width: ListView.view.width
            height: strip.controller.choiceMetrics.rowHeight
            leftPadding: strip.controller.choiceMetrics.labelInset
            rightPadding: strip.controller.choiceMetrics.labelInset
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
                backgroundColor: Qt.tint(Theme.surfacePopup, option.fill)
                originRoot: option.surfaceRoot
                rootOrigin: Qt.point(0, 0)
                color: option.selected
                       ? Theme.accentDefault : option.pointerOver
                       ? Theme.textEmphasis : Theme.textPrimary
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
            id: choices
            function place() {
                const frame = PopupWindowStyle.placeChoice(control, control.count,
                    control.currentIndex, padding, strip.controller.choiceMetrics)
                if (!frame.bounds.width || !frame.bounds.height) return
                x = frame.bounds.x
                y = frame.bounds.y
                width = frame.bounds.width
                height = frame.bounds.height
                surface.backdrop = frame.backdrop
            }
            onAboutToShow: {
                strip.controller.openSelectorPopup(control)
                place()
            }
            Connections {
                target: strip.controller
                enabled: choices.visible
                function onMetricsChanged() { choices.place() }
                function onPopupStyleChanged() { choices.place() }
            }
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
                }
            }
            background: ScreenControlShape {
                id: surface
                radius: 6
                fill: Theme.surfacePopup
                stroke: strip.controller.systemPopupBorder ? "transparent" : Theme.controlBorderDefault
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
            tint: !tool.enabled ? Theme.iconDisabled : tool.checked
                  ? Theme.accentDefault : !tool.checkable && tool.hovered
                  ? Theme.textEmphasis : Theme.iconPrimary
        }
        background: ScreenControlShape {
            originRoot: strip
            rootOrigin: strip.windowOrigin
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
        originRoot: strip
        rootOrigin: strip.windowOrigin
        underlyingColor: Theme.surfacePanel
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
                            color: Theme.textPrimary
                            backgroundColor: Theme.surfacePanel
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
