pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

Item {
    id: row
    required property Item editorForm
    required property var list
    required property int index
    required property string speakerId
    required property var options
    required property int optionIndex
    required property color speakerColor
    required property real positionPercent
    readonly property color fill: list.currentIndex === index ? Theme.selectionInactiveFill :
        hover.hovered ? Theme.controlFillDefault : "transparent"

    component Label: Ui.ThemedLabel {
        height: UiMetrics.controlHeight
        width: implicitWidth
        color: Theme.textPrimary
        font: row.editorForm.controlFont
    }
    HoverHandler { id: hover }
    TapHandler { onTapped: row.list.currentIndex = row.index }
    Ui.ControlSurface {
        anchors.fill: parent
        radius: UiMetrics.itemRadius; fill: row.fill
    }

    Row {
        id: content
        y: 4
        x: 8
        spacing: 8
        Item {
            id: handle
            objectName: "mixHandle-" + row.speakerId
            width: UiMetrics.controlHeight; height: UiMetrics.controlHeight
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTranslate("SpeakerMixList", "Reorder %1").arg(choice.displayText)
            Keys.onUpPressed: row.editorForm.sources.moveSource(row.index, row.index - 1)
            Keys.onDownPressed: row.editorForm.sources.moveSource(row.index, row.index + 2)
            Ui.EditorIcon {
                anchors.fill: parent
                glyph: "re_order_dots_vertical_16_regular"
                tint: Theme.iconPrimary
            }
        }
        Item {
            id: dot
            width: 10; height: UiMetrics.controlHeight
            Ui.ControlSurface {
                x: 0.5; y: 9.5
                width: 9; height: 9
                radius: width / 2
                fill: row.speakerColor
            }
        }
        Label { id: speakerLabel; text: qsTranslate("SpeakerMixList", "Speaker: ") }
        Ui.ThemedChoice {
            id: choice
            objectName: "mixChoice-" + row.speakerId
            readonly property real available: row.width - 2 * content.x - 5 * content.spacing
                - handle.width - dot.width - speakerLabel.width - positionLabel.width - boundary.width
            width: Math.min(Math.max(0, available),
                            Math.max(120, row.editorForm.speakerNameWidth + leftPadding + rightPadding))
            font: row.editorForm.controlFont
            model: row.options
            textRole: "name"
            enabledRole: "available"
            currentIndex: row.optionIndex
            Accessible.name: qsTranslate("SpeakerMixList", "Speaker: ")
            onActivated: i => row.editorForm.sources.replaceSource(row.index, i)
            function choose(start, step) {
                for (let i = start; i >= 0 && i < count; i += step) {
                    if (row.options[i].available) {
                        row.editorForm.sources.replaceSource(row.index, i)
                        return
                    }
                }
            }
            Keys.onPressed: event => {
                if (popup.visible || event.modifiers !== Qt.NoModifier) return
                if (event.key === Qt.Key_Home) choose(0, 1)
                else if (event.key === Qt.Key_End) choose(count - 1, -1)
                else if (event.key === Qt.Key_Up) choose(currentIndex - 1, -1)
                else if (event.key === Qt.Key_Down) choose(currentIndex + 1, 1)
                else return
                event.accepted = true
            }
        }
        Label { id: positionLabel; text: qsTranslate("SpeakerMixList", "Position: ") }
        Item {
            id: boundary
            objectName: "mixBoundary-" + row.speakerId
            width: 84; height: UiMetrics.controlHeight
            activeFocusOnTab: row.index > 0
            Accessible.role: Accessible.SpinBox
            Accessible.name: qsTranslate("SpeakerMixList", "Position: ") + choice.displayText
            Accessible.description: Math.round(row.positionPercent) + "%"
            Accessible.onIncreaseAction: row.editorForm.sources.setBoundary(row.index, row.positionPercent + 1)
            Accessible.onDecreaseAction: row.editorForm.sources.setBoundary(row.index, row.positionPercent - 1)
            function edit() {
                if (!row.index) return
                number.visible = true
                number.text = row.positionPercent.toLocaleString(Qt.locale(), 'g', 12)
                number.edited = false
                number.forceActiveFocus()
                number.selectAll()
            }
            Keys.onReturnPressed: edit()
            Keys.onEnterPressed: edit()
            Keys.onLeftPressed: row.editorForm.sources.setBoundary(row.index, row.positionPercent - 1)
            Keys.onRightPressed: row.editorForm.sources.setBoundary(row.index, row.positionPercent + 1)
            Ui.ControlSurface {
                anchors.fill: parent
                radius: 3; fill: Theme.speakerMixPositionFill
                stroke: boundary.activeFocus ? Theme.controlBorderFocus : Theme.speakerMixPositionBorder
            }
            Label {
                anchors.fill: parent
                horizontalAlignment: Qt.AlignHCenter
                text: Math.round(row.positionPercent).toLocaleString(Qt.locale(), 'f', 0) + "%"
                color: Theme.speakerMixPositionText
            }
            TapHandler { onDoubleTapped: boundary.edit() }
            Ui.ThemedTextField {
                id: number
                objectName: "mixBoundaryInput-" + row.speakerId
                anchors.fill: parent
                visible: false
                horizontalAlignment: TextInput.AlignHCenter
                font: row.editorForm.controlFont
                Accessible.name: qsTranslate("SpeakerMixList", "Position: ")
                property bool edited: false
                onTextEdited: edited = true
                function finish() {
                    if (!visible) return
                    visible = false
                    if (edited) row.editorForm.sources.submitBoundary(row.index, text)
                }
                function acceptKey(event) {
                    if (inputMethodComposing) return
                    finish()
                    boundary.forceActiveFocus()
                    event.accepted = true
                }
                Keys.onReturnPressed: event => acceptKey(event)
                Keys.onEnterPressed: event => acceptKey(event)
                onAccepted: { finish(); boundary.forceActiveFocus() }
                onActiveFocusChanged: if (!activeFocus && !editContext.ownsFocus()) finish()
                Connections {
                    target: number.editContext
                    function onFocusLost() { number.finish() }
                }
                Keys.onEscapePressed: event => { visible = false; boundary.forceActiveFocus(); event.accepted = true }
            }
        }
    }
}
