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

    component Button: Ui.ThemedTextButton {
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
        underlyingColor: form.surface
        font: form.controlFont
    }

    Rectangle { anchors.fill: parent; color: form.surface }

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
            onClicked: prompt.ask("save")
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
                    onTriggered: prompt.ask("initialize")
                }
                Basic.MenuItem {
                    objectName: "mixDelete"
                    text: qsTranslate("SpeakerMixDialog", "Delete")
                    enabled: form.editor.presetIndex > 0
                    onTriggered: prompt.ask("delete")
                }
            }
        }
    }

    Flow {
        id: tags
        y: toolbar.height + 12
        width: parent.width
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
                    backgroundColor: Qt.tint(form.surface, tag.fill)
                }
                background: Ui.ScreenControlShape {
                    originRoot: form; rootOrigin: form.rootOrigin
                    fill: tag.fill
                    stroke: form.colors[tag.selected ? (tag.hovered ? "accent.hover" : "control.border.checked")
                                                     : "control.border.default"]
                }
                onClicked: form.editor.toggleSource(modelData.sourceId)
            }
        }
    }

    ListView {
        id: rows
        objectName: "mixRows"
        anchors.top: tags.bottom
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

    Basic.Popup {
        id: prompt
        objectName: "mixPrompt"
        property string operation
        readonly property bool naming: operation === "save"
        function ask(operation) {
            prompt.operation = operation
            input.text = form.editor.presetIndex > 0 ? form.editor.presetNames[form.editor.presetIndex] : ""
            open()
        }
        function confirm() {
            if (naming) form.editor.savePreset(input.text)
            else if (operation === "delete") form.editor.deletePreset()
            else form.editor.initializePreset()
            close()
        }
        anchors.centerIn: parent
        width: Math.min(350, form.width - 16)
        padding: 16
        focus: true
        modal: true
        closePolicy: Basic.Popup.CloseOnEscape
        onOpened: {
            if (naming) { input.forceActiveFocus(); input.selectAll() }
            else cancel.forceActiveFocus()
        }
        background: Rectangle {
            color: form.colors["surface.popup"]
            radius: 6
            border.color: form.colors["control.border.default"]
        }
        contentItem: Column {
            spacing: 12
            Ui.ScreenLabel {
                width: parent.width
                height: implicitHeight
                originRoot: form; rootOrigin: form.rootOrigin
                font: form.controlFont
                wrap: true
                text: prompt.naming ? qsTranslate("SpeakerMixDialog", "Preset name") :
                    prompt.operation === "delete" ? qsTranslate("SpeakerMixDialog", "Delete this preset?") :
                    qsTranslate("SpeakerMixDialog", "Reset to init preset?\nAll current mix settings will be lost.")
                color: form.colors["text.primary"]
                backgroundColor: form.colors["surface.popup"]
            }
            Ui.ThemedTextField {
                id: input
                objectName: "mixPresetName"
                visible: prompt.naming
                width: parent.width
                font: form.controlFont
                colors: form.colors
                originRoot: form; rootOrigin: form.rootOrigin
                Accessible.name: qsTranslate("SpeakerMixDialog", "Preset name")
                onAccepted: prompt.confirm()
            }
            Row {
                anchors.right: parent.right
                spacing: 6
                Button {
                    objectName: "mixPromptAccept"
                    text: prompt.naming ? qsTranslate("QPlatformTheme", "OK") : qsTranslate("QPlatformTheme", "Yes")
                    onClicked: prompt.confirm()
                }
                Button {
                    id: cancel
                    objectName: "mixPromptCancel"
                    text: prompt.naming ? qsTranslate("QPlatformTheme", "Cancel") : qsTranslate("QPlatformTheme", "No")
                    onClicked: prompt.close()
                }
            }
        }
    }
}
