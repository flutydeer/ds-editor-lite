pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

FocusScope {
    id: form
    required property QtObject editor
    required property var sources
    required property font controlFont
    property point rootOrigin: Qt.point(0, 0)
    readonly property var colors: editor.mixColors
    readonly property color surface: colors["surface.window"]
    implicitWidth: 424
    implicitHeight: toolbar.height + tags.height + 36 + 192 + barSlot.height

    property Window activePrompt: null
    property Item lastPromptButton: null
    signal promptVisibleChanged(bool visible)
    function askPrompt(kind) {
        if (activePrompt) return
        lastPromptButton = kind === "save" ? save : more
        activePrompt = promptComponent.createObject(form, {operation: kind, transientParent: editor.promptOwner()})
        activePrompt.openForOwner()
    }
    function restorePromptFocus() {
        if (!activePrompt && lastPromptButton) lastPromptButton.forceActiveFocus(Qt.PopupFocusReason)
    }
    function dismissPrompt(): bool {
        if (!activePrompt) return false
        activePrompt.close()
        return true
    }

    component Button: Ui.ThemedTextButton {
        id: action
        implicitWidth: contentItem.implicitWidth + 24
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
        underlyingColor: Qt.tint(form.surface, fill)
        font: form.controlFont
        background: Ui.ScreenControlShape {
            originRoot: form; rootOrigin: form.rootOrigin
            fill: action.fill; underlay: action.fill
        }
    }

    Rectangle { anchors.fill: parent; color: form.surface }
    Connections {
        target: form.editor
        function onSourceDragCanceled() { rows.cancelDrag() }
    }

    Row {
        id: toolbar
        width: parent.width
        spacing: 6
        Ui.ThemedChoice {
            id: presets
            objectName: "mixPresets"
            width: Math.max(0, toolbar.width - save.width - more.width - 12)
            colors: form.colors
            originRoot: form
            rootOrigin: form.rootOrigin
            underlyingColor: form.surface
            font: form.controlFont
            model: form.editor.presetNames
            currentIndex: form.editor.presetIndex
            Accessible.name: qsTranslate("SpeakerMixDialog", "Preset")
            onActivated: choice => form.editor.selectPreset(choice)
        }
        Button {
            id: save
            objectName: "mixSave"
            text: qsTranslate("SpeakerMixDialog", "Save As")
            onClicked: form.askPrompt("save")
        }
        Button {
            id: more
            objectName: "mixMore"
            text: qsTranslate("SpeakerMixDialog", "More...")
            onClicked: menu.popup(more, 0, more.height)
            Basic.Menu {
                id: menu
                objectName: "mixMenu"
                popupType: Basic.Popup.Item
                palette.window: form.colors["surface.popup"]
                palette.windowText: form.colors["text.primary"]
                palette.highlight: form.colors["selection.fill"]
                font: form.controlFont
                Basic.MenuItem {
                    objectName: "mixInitialize"
                    text: qsTranslate("SpeakerMixDialog", "Initialize")
                    onTriggered: Qt.callLater(() => form.askPrompt("initialize"))
                }
                Basic.MenuItem {
                    objectName: "mixDelete"
                    text: qsTranslate("SpeakerMixDialog", "Delete")
                    enabled: form.editor.presetIndex > 0
                    onTriggered: Qt.callLater(() => form.askPrompt("delete"))
                }
            }
        }
    }

    Flickable {
        id: tagViewport
        y: toolbar.height + 12
        width: parent.width
        height: Math.min(tags.implicitHeight,
                         Math.max(30, form.height - toolbar.height - barSlot.height - 36 - Math.min(108, form.height / 2)))
        contentWidth: width
        contentHeight: tags.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        Basic.ScrollBar.vertical: Basic.ScrollBar {}
        Flow {
            id: tags
            width: tagViewport.width
            spacing: 6
            Button {
                objectName: "mixAll"
                text: qsTranslate("SpeakerMixDialog", "All")
                onClicked: form.editor.selectAllSources()
            }
            Button {
                objectName: "mixInvert"
                text: qsTranslate("SpeakerMixDialog", "Invert")
                onClicked: form.editor.invertSources()
            }
            Repeater {
                model: form.sources.speakers
                Basic.Button {
                    id: tag
                    required property var modelData
                    objectName: "mixTag-" + modelData.sourceId
                    text: modelData.name
                    readonly property bool selected: form.sources.labels.includes(modelData.sourceId)
                    Accessible.checkable: true
                    Accessible.checked: selected
                    hoverEnabled: true
                    font: form.controlFont
                    padding: 0
                    implicitHeight: 30
                    implicitWidth: tagLabel.implicitWidth + 26
                    readonly property color fill: hovered ?
                        form.colors[selected ? "accent.subtle" : "control.fill.hover"] : "transparent"
                    contentItem: Ui.ScreenLabel {
                        id: tagLabel
                        text: tag.text
                        font: tag.font
                        horizontalAlignment: Qt.AlignHCenter
                        originRoot: form; rootOrigin: form.rootOrigin
                        color: form.colors[tag.selected ? (tag.hovered ? "accent.hover" : "accent.default")
                                                       : "control.foreground.default"]
                        backgroundColor: Qt.tint(Qt.tint(form.surface, tag.hovered ? form.colors["control.fill.hover"] : "transparent"), tag.fill)
                    }
                    background: Item {
                        Repeater {
                            model: 2
                            Ui.ScreenControlShape {
                                required property int index
                                anchors.fill: parent
                                originRoot: form; rootOrigin: form.rootOrigin
                                fill: index === 0 ? (tag.hovered ? form.colors["control.fill.hover"] : "transparent") : tag.fill
                                stroke: form.colors[index === 1 && tag.selected ? (tag.hovered ? "accent.hover" : "control.border.checked")
                                                               : "control.border.default"]
                            }
                        }
                    }
                    onClicked: form.editor.toggleSource(modelData.sourceId)
                }
            }
        }
    }

    ListView {
        id: rows
        objectName: "mixRows"
        anchors.top: tagViewport.bottom
        anchors.topMargin: 12
        anchors.bottom: barSlot.top
        anchors.bottomMargin: 12
        width: parent.width
        clip: true
        model: form.sources
        currentIndex: -1
        boundsBehavior: Flickable.StopAtBounds
        Basic.ScrollBar.vertical: Basic.ScrollBar {}
        readonly property int rowHeight: 36
        property int dragIndex: -1
        property real dragY: -1
        readonly property int insertion: {
            const y = dragY + contentY - originY
            if (dragIndex < 0 || dragY < 0 || dragY > height || y < 0 || y >= count * rowHeight)
                return -1
            const slot = Math.floor(y / rowHeight + 0.5)
            return slot === dragIndex || slot === dragIndex + 1 ? -1 : slot
        }
        function cancelDrag() {
            grip.sourceIndex = -1
            grip.preview = null
            dragIndex = -1
            dragY = -1
        }
        function finishDrag() {
            const from = dragIndex
            const to = insertion
            cancelDrag()
            if (to >= 0) form.sources.moveSource(from, to)
        }
        Keys.onEscapePressed: event => {
            event.accepted = dragIndex >= 0
            if (event.accepted) cancelDrag()
        }
        Timer {
            interval: 30
            repeat: true
            running: rows.dragIndex >= 0 && (rows.dragY < 20 || rows.dragY > rows.height - 20)
            onTriggered: rows.contentY = Math.max(rows.originY, Math.min(rows.originY + rows.contentHeight - rows.height,
                rows.contentY + (rows.dragY < 20 ? -8 : 8)))
        }
        delegate: SpeakerMixRow {
            width: rows.width
            height: rows.rowHeight
            editorForm: form
            list: rows
        }
        MouseArea {
            id: grip
            parent: rows
            z: 2
            x: 8; width: 28; height: rows.height
            preventStealing: true
            cursorShape: Qt.SizeAllCursor
            property int sourceIndex: -1
            property point origin
            property point current
            property real hotSpotY: 0
            property var preview: null
            onPressed: mouse => {
                const content = mapToItem(rows.contentItem, mouse.x, mouse.y)
                sourceIndex = rows.indexAt(content.x, content.y)
                mouse.accepted = sourceIndex >= 0
                if (mouse.accepted) {
                    rows.currentIndex = sourceIndex
                    rows.forceActiveFocus(Qt.MouseFocusReason)
                    origin = Qt.point(mouse.x, mouse.y)
                    current = origin
                    const item = rows.itemAtIndex(sourceIndex)
                    hotSpotY = content.y - item.y
                    preview = {speakerId: item.speakerId, options: item.options, optionIndex: item.optionIndex,
                               speakerColor: item.speakerColor, positionPercent: item.positionPercent}
                }
            }
            onPositionChanged: mouse => {
                if (!pressed || sourceIndex < 0) return
                current = Qt.point(mouse.x, mouse.y)
                if (rows.dragIndex < 0 && Math.abs(mouse.x - origin.x) + Math.abs(mouse.y - origin.y) >= Qt.styleHints.startDragDistance)
                    rows.dragIndex = sourceIndex
                if (rows.dragIndex >= 0)
                    rows.dragY = mouse.x + x >= 0 && mouse.x + x < rows.width ? mouse.y : -1
            }
            onReleased: rows.finishDrag()
            onCanceled: rows.cancelDrag()
        }
        Loader {
            parent: rows
            z: 2
            active: rows.dragIndex >= 0 && grip.preview !== null
            x: grip.current.x - grip.origin.x
            y: grip.current.y - grip.hotSpotY
            width: rows.width; height: rows.rowHeight
            opacity: 0.65
            sourceComponent: SpeakerMixRow {
                editorForm: form
                list: rows
                index: rows.dragIndex
                speakerId: grip.preview?.speakerId ?? ""
                options: grip.preview?.options ?? []
                optionIndex: grip.preview?.optionIndex ?? -1
                speakerColor: grip.preview?.speakerColor ?? "transparent"
                positionPercent: grip.preview?.positionPercent ?? 0
                Accessible.ignored: true
            }
        }
        Rectangle {
            objectName: "mixDropIndicator"
            parent: rows
            visible: rows.insertion >= 0
            width: rows.width
            height: 2
            y: Math.max(0, Math.min(rows.height - height, rows.insertion * rows.rowHeight + rows.originY - rows.contentY - 1))
            color: form.colors["speakerMix.dividerDragging"]
            z: 3
        }
    }
    Item {
        id: barSlot
        objectName: "speakerMixBarSlot"
        anchors.bottom: parent.bottom
        width: parent.width
        height: 42
    }

    Component {
        id: promptComponent
        Ui.PresetPrompt {
            id: prompt
            required property string operation
            controlPrefix: "mix"
            naming: operation === "save"
            message: naming ? qsTranslate("SpeakerMixDialog", "Preset name") :
                operation === "delete" ? qsTranslate("SpeakerMixDialog", "Delete this preset?") :
                qsTranslate("SpeakerMixDialog", "Reset to init preset?\nAll current mix settings will be lost.")
            initialText: form.editor.presetIndex > 0 ? form.editor.presetNames[form.editor.presetIndex] : ""
            colors: form.colors
            metrics: form.editor.promptLayout()
            controlFont: form.controlFont
            onConfirmed: value => {
                if (naming) form.editor.savePreset(value)
                else if (operation === "delete") form.editor.deletePreset()
                else form.editor.initializePreset()
            }
            onVisibleChanged: {
                form.promptVisibleChanged(visible)
                if (!visible && form.activePrompt === prompt) {
                    form.activePrompt = null
                    destroy()
                }
            }
        }
    }
}
