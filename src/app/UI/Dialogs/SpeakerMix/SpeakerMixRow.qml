pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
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
    readonly property var colors: editorForm.colors
    readonly property color fill: list.currentIndex === index ? colors["selection.inactiveFill"] :
        hover.hovered ? colors["control.fill.default"] : "transparent"
    readonly property color surface: Qt.tint(editorForm.surface, fill)

    component Label: Ui.ScreenLabel {
        height: 28
        width: implicitWidth
        color: row.colors["text.primary"]
        font: row.editorForm.controlFont
        backgroundColor: row.surface
        originRoot: row.editorForm
        rootOrigin: row.editorForm.rootOrigin
    }
    HoverHandler { id: hover }
    TapHandler { onTapped: row.list.currentIndex = row.index }
    Ui.ScreenControlShape {
        anchors.fill: parent
        originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
        radius: 6; fill: row.fill
    }

    Row {
        id: content
        y: 4
        x: 8
        spacing: 8
        Item {
            id: handle
            objectName: "mixHandle-" + row.speakerId
            width: 28; height: 28
            activeFocusOnTab: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTranslate("SpeakerMixList", "Reorder") + " " + choice.displayText
            Keys.onUpPressed: row.editorForm.sources.moveSource(row.index, row.index - 1)
            Keys.onDownPressed: row.editorForm.sources.moveSource(row.index, row.index + 2)
            Ui.ScreenPixmapIcon {
                anchors.fill: parent
                glyph: "re_order_dots_vertical_16_regular"
                tint: row.colors["icon.primary"]
                originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
            }
        }
        Item {
            width: 10; height: 28
            Ui.ScreenControlShape {
                anchors.centerIn: parent
                width: 10; height: 10
                radius: 5; circle: true
                fill: row.speakerColor
                originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
            }
        }
        Label { text: qsTranslate("SpeakerMixList", "Speaker: ") }
        Ui.ThemedChoice {
            id: choice
            objectName: "mixChoice-" + row.speakerId
            width: 120
            colors: row.colors
            originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
            underlyingColor: row.surface
            font: row.editorForm.controlFont
            model: row.options
            textRole: "name"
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
            delegate: Basic.ItemDelegate {
                required property int index
                required property var modelData
                width: choice.popup.availableWidth
                font: choice.font
                text: modelData.name
                enabled: modelData.available
                highlighted: choice.highlightedIndex === index
                palette.buttonText: row.colors[enabled ? "text.primary" : "control.foreground.disabled"]
            }
        }
        Label { text: qsTranslate("SpeakerMixList", "Position: ") }
        Item {
            id: boundary
            objectName: "mixBoundary-" + row.speakerId
            width: 84; height: 28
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
            Ui.ScreenControlShape {
                anchors.fill: parent
                originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
                radius: 3; fill: row.colors["speakerMix.position.fill"]
                stroke: row.colors[boundary.activeFocus ? "control.border.focus" : "speakerMix.position.border"]
            }
            Label {
                anchors.fill: parent
                horizontalAlignment: Qt.AlignHCenter
                text: Math.round(row.positionPercent).toLocaleString(Qt.locale(), 'f', 0) + "%"
                color: row.colors["speakerMix.position.text"]
                backgroundColor: Qt.tint(row.surface, row.colors["speakerMix.position.fill"])
            }
            TapHandler { onDoubleTapped: boundary.edit() }
            Ui.ThemedTextField {
                id: number
                objectName: "mixBoundaryInput-" + row.speakerId
                anchors.fill: parent
                visible: false
                horizontalAlignment: TextInput.AlignHCenter
                originRoot: row.editorForm; rootOrigin: row.editorForm.rootOrigin
                colors: row.colors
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
                onActiveFocusChanged: if (!activeFocus) finish()
                Keys.onEscapePressed: event => { visible = false; boundary.forceActiveFocus(); event.accepted = true }
            }
        }
    }
}
