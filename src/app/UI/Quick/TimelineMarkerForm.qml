pragma ComponentBehavior: Bound
import QtQuick
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls

Item {
    id: form
    required property QtObject editor
    required property bool popup
    property bool nativeBorder: false
    readonly property point rootOrigin: Geometry.sceneOrigin(form)
    readonly property color surface: popup ? Theme.surfacePopup : Theme.surfaceWindow
    readonly property int margin: popup ? (nativeBorder ? 12 : 13) : 0
    readonly property int editorHeight: editor.isTempo ? 82 : 64
    readonly property int fieldSpacing: 6
    readonly property real meterSeparatorWidth: slash.implicitWidth + 2 * fieldSpacing
    readonly property real denominatorWidth: Math.max(denominator.implicitWidth,
        denominator.contentItem.implicitWidth + denominator.leftPadding + denominator.rightPadding + 1)
    readonly property real minimumBodyWidth: editor.isTempo
        ? Math.max(popup ? 160 - 2 * margin : 136, number.implicitWidth, tap.implicitWidth)
        : Math.max(presetWidth, 2 * Math.max(number.implicitWidth, denominatorWidth) + meterSeparatorWidth)
    readonly property real presetWidth: Math.ceil(preset0.implicitWidth + preset1.implicitWidth + preset2.implicitWidth + preset3.implicitWidth + 18)
    implicitWidth: Math.max(minimumBodyWidth, popup ? heading.implicitWidth : 0) + 2 * margin
    implicitHeight: editorHeight + 2 * margin + (popup ? heading.implicitHeight + 8 : 0)
    width: implicitWidth; height: implicitHeight
    property QtObject transport
    property QtObject dialog
    Connections {
        target: form.transport ?? null
        function onEscapePressed() {
            if (number.dismissMenu()) return
            if (denominatorMenu.visible) {
                denominatorMenu.close()
                return
            }
            number.discard()
            form.transport.cancelEditing()
        }
    }
    Connections {
        target: form.dialog ?? null
        function onSubmitRequested() {
            if (number.finish()) form.dialog.confirmInput()
        }
    }

    Rectangle {
        anchors.fill: parent
        color: form.surface
        border.width: form.popup && !form.nativeBorder ? 1 : 0
        border.color: Theme.controlBorderDefault
    }
    ScreenLabel {
        id: heading
        x: form.margin; y: form.margin
        width: form.width - 2 * form.margin; height: implicitHeight
        visible: form.popup
        clipGlyphs: true
        text: form.editor.isTempo ? qsTranslate("TempoPopup", "Tempo") : qsTranslate("TimeSignaturePopup", "Time Signature")
        font: Qt.font({family: form.editor.controlFont.family, pixelSize: 12})
        color: Theme.textSecondary; backgroundColor: form.surface
        originRoot: form; rootOrigin: form.rootOrigin
    }
    Item {
        id: body
        x: form.margin; y: form.margin + (form.popup ? heading.implicitHeight + 8 : 0)
        width: form.width - 2 * form.margin; height: form.editorHeight
        ExpressionField {
            id: number
            objectName: form.editor.isTempo ? "spinTempo" : "spinNumerator"
            Accessible.name: form.editor.isTempo ? qsTranslate("TempoPopup", "Tempo") : qsTranslate("TimeSignaturePopup", "Time Signature")
            width: form.editor.isTempo ? body.width : Math.max(0, Math.round((body.width - form.meterSeparatorWidth) / 2))
            height: 28
            font: form.editor.controlFont
            originRoot: form; rootOrigin: form.rootOrigin
            formattedValue: form.editor.numberText
            underlyingColor: form.surface
            popup: form.popup
            stepModifier: form.editor.stepModifier
            commitValue: text => form.editor.submitNumber(text)
            nextFocusItem: form.editor.isTempo ? tap : denominator
            onStepped: steps => form.editor.stepNumber(steps)
            onConfirmed: if (form.dialog) form.dialog.confirmInput()
        }
        ScreenLabel {
            id: slash
            visible: !form.editor.isTempo
            x: number.width + form.fieldSpacing
            width: implicitWidth; height: 28
            text: "/"; horizontalAlignment: Qt.AlignHCenter
            clipGlyphs: true
            font: form.popup ? Qt.font({family: form.editor.controlFont.family, pixelSize: 14, bold: true}) : form.editor.controlFont
            color: form.popup ? Theme.textEmphasis : Theme.textPrimary; backgroundColor: form.surface
            originRoot: form; rootOrigin: form.rootOrigin
        }
        ThemedChoice {
            id: denominator
            objectName: "cbDenominator"
            visible: !form.editor.isTempo
            x: slash.x + slash.width + form.fieldSpacing; width: Math.max(0, body.width - x)
            height: 28
            model: form.editor.denominators
            currentIndex: form.editor.denominatorIndex
            onActivated: index => form.editor.selectDenominator(index)
            originRoot: form; rootOrigin: form.rootOrigin; underlyingColor: form.surface
            popup: null
            function showOptions() {
                if (denominatorMenu.visible) denominatorMenu.close()
                else {
                    denominator.forceActiveFocus(Qt.PopupFocusReason)
                    denominatorMenu.popup(denominator, PopupWindowStyle.below(denominator, Qt.size(denominatorMenu.width, denominatorMenu.height)))
                    denominatorMenu.currentIndex = denominator.currentIndex
                }
            }
            Accessible.onPressAction: showOptions()
            Keys.onPressed: function(event) {
                if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter ||
                    event.key === Qt.Key_F4 || (event.key === Qt.Key_Down && (event.modifiers & Qt.AltModifier))) {
                    showOptions()
                    event.accepted = true
                }
            }
            TapHandler { onTapped: denominator.showOptions() }
            ChoiceNavigation {
                id: navigation
                popupVisible: denominatorMenu.visible
                popupContent: denominatorMenu.contentItem
                currentIndex: denominator.currentIndex
                highlightedIndex: denominatorMenu.currentIndex
            }
            Basic.Menu {
                id: denominatorMenu
                objectName: "denominatorMenu"
                popupType: Basic.Popup.Window
                width: denominator.width
                padding: 4
                font: denominator.font
                palette.window: Theme.surfacePopup
                background: PopupSurface {
                    popup: denominatorMenu
                    color: Theme.surfacePopup
                    outline: Theme.controlBorderDefault
                }
                Instantiator {
                    model: denominator.model
                    delegate: Basic.MenuItem {
                        id: option
                        required property int index
                        required property var modelData
                        readonly property bool selected: index === navigation.displayedIndex
                        text: modelData
                        checkable: true
                        checked: index === denominator.currentIndex
                        Keys.forwardTo: [navigation]
                        palette.windowText: (selected ? Theme.accentDefault : Theme.textPrimary)
                        background: Rectangle {
                            implicitWidth: 200
                            implicitHeight: 40
                            x: 1; y: 1
                            width: option.width - 2
                            height: option.height - 2
                            radius: 4
                            color: option.selected ? Theme.selectionFill
                                 : option.down ? Theme.controlFillPressed
                                 : option.hovered ? Theme.controlFillHover
                                 : "transparent"
                            border.color: option.palette.dark
                            border.width: Qt.styleHints.accessibility.contrastPreference === Qt.HighContrast && option.highlighted ? 1 : 0
                        }
                        onTriggered: form.editor.selectDenominator(index)
                    }
                    onObjectAdded: (index, item) => denominatorMenu.insertItem(index, item)
                    onObjectRemoved: (index, item) => denominatorMenu.removeItem(item)
                }
            }
            wheelEnabled: false
            font: form.editor.controlFont
            Accessible.name: qsTranslate("TimeSignaturePopup", "Time Signature")
        }
        ThemedTextButton {
            id: tap
            objectName: "btnTapTempo"
            visible: form.editor.isTempo
            y: 34; width: body.width; height: 48
            originRoot: form; rootOrigin: form.rootOrigin; underlyingColor: form.surface
            text: form.editor.tapText
            font: form.popup && form.editor.stable ? Qt.font({family: form.editor.controlFont.family, bold: true, pixelSize: 18}) : form.editor.controlFont
            Accessible.name: text
            onPressed: form.editor.recordTap()
            readonly property color baseFill: form.popup ? Theme.controlFillDefault : fill
            // The background keeps its hover color while the button face is pressed.
            underlay: !form.popup && enabled && down
                ? (hovered ? Theme.controlFillHover : Theme.controlFillDefault) : baseFill
            readonly property color surfaceFill: Qt.tint(Qt.tint(form.surface, underlay), baseFill)
            property real progress: 0
            readonly property real requestedProgress: form.editor.tapProgress
            readonly property real animationScale: form.editor.animationScale
            readonly property bool stable: form.editor.stable
            function updateProgress() {
                tapMotion.stop()
                if (!animationScale || progress === requestedProgress) {
                    progress = requestedProgress
                    return
                }
                tapMotion.from = progress
                tapMotion.to = requestedProgress
                tapMotion.duration = Math.round(150 * animationScale)
                tapMotion.start()
            }
            onRequestedProgressChanged: updateProgress()
            onAnimationScaleChanged: if (tapMotion && tapMotion.running) updateProgress()
            NumberAnimation {
                id: tapMotion
                target: tap; property: "progress"
                easing.type: Easing.OutCubic
            }
            Connections {
                target: form.editor
                function onTapReset() {
                    tapMotion.stop()
                    tap.progress = 0
                }
            }
            background: Item {
                component TapFill: ScreenControlShape {
                    anchors.fill: parent
                    fill: tap.baseFill
                    radius: 4; originRoot: form; rootOrigin: form.rootOrigin
                }
                TapFill { fill: tap.underlay }
                TapFill { stroke: tap.visualFocus ? Theme.accentDefault : "transparent" }
                Item {
                    width: tap.progress * parent.width; height: parent.height
                    clip: true
                    ScreenControlShape {
                        width: tap.width; height: tap.height
                        fill: form.popup ? Theme.selectionFill : Qt.rgba(155/255,186/255,1,80/255)
                        radius: 4; originRoot: form; rootOrigin: form.rootOrigin
                    }
                }
            }
            contentItem: ScreenLabel {
                text: tap.text; font: tap.font; horizontalAlignment: Qt.AlignHCenter
                color: form.popup && tap.stable ? Theme.textAccent : Theme.controlForegroundDefault
                backgroundColor: tap.surfaceFill
                layeredBackground: tap.progress > 0
                originRoot: form; rootOrigin: form.rootOrigin
            }
        }
        Row {
            id: presets
            visible: !form.editor.isTempo
            y: 36; width: parent.width; height: 28; spacing: 6
            component Preset: ThemedTextButton {
                required property int cell
                required property int beats
                required property int unit
                objectName: "preset" + beats + "_" + unit
                text: beats.toLocaleString(Qt.locale(), "f", 0) + "/" + unit.toLocaleString(Qt.locale(), "f", 0)
                readonly property real cellWidth: (presets.width - 3 * presets.spacing) / 4
                width: Math.round((cell + 1) * cellWidth) - Math.round(cell * cellWidth); height: 28
                font: form.editor.controlFont
                originRoot: form; rootOrigin: form.rootOrigin; underlyingColor: form.surface
                onClicked: form.editor.selectPreset(beats, unit)
            }
            Preset { id: preset0; cell: 0; beats: 4; unit: 4 }
            Preset { id: preset1; cell: 1; beats: 2; unit: 4 }
            Preset { id: preset2; cell: 2; beats: 3; unit: 4 }
            Preset { id: preset3; cell: 3; beats: 6; unit: 8 }
        }
    }
}
