pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "qrc:/ui" as Ui

FocusScope {
    id: form
    objectName: "speakerMixForm"
    focus: true
    required property QtObject editor
    required property var sources
    readonly property font controlFont: ControlStyle.controlFont
    FontMetrics { id: metrics; font: form.controlFont }
    readonly property int speakerNameWidth: {
        let widest = 0
        for (const speaker of sources.speakers)
            widest = Math.max(widest, metrics.advanceWidth(speaker.name))
        return Math.ceil(widest)
    }
    required property Item mixBar
    Component.onCompleted: {
        mixBar.parent = barSlot
        mixBar.anchors.fill = barSlot
    }
    readonly property color surface: Theme.surfaceWindow
    implicitWidth: 424
    implicitHeight: toolbar.height + tags.height + 36 + 192 + barSlot.height

    Connections {
        target: form.editor
        function onPromptFinished(naming) {
            const button = naming ? save : more
            button.forceActiveFocus(Qt.PopupFocusReason)
        }
    }

    component Button: Ui.ThemedTextButton {
        outlined: false
        font: form.controlFont
    }

    Rectangle { anchors.fill: parent; color: form.surface }
    Connections {
        target: form.editor
        function onSourceDragCanceled() { rows.cancelDrag() }
    }

    Row {
        id: toolbar
        width: parent.width
        spacing: UiMetrics.controlSpacing
        Ui.ThemedChoice {
            id: presets
            objectName: "mixPresets"
            width: Math.max(0, toolbar.width - save.width - more.width - 12)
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
            onClicked: form.editor.promptSavePreset()
        }
        Button {
            id: more
            objectName: "mixMore"
            text: qsTranslate("SpeakerMixDialog", "More...")
            onClicked: menu.openBelow(more)
            Ui.ThemedMenu {
                id: menu
                objectName: "mixMenu"
                Ui.QuickMenuChoice {
                    menuFont: menu.font
                    objectName: "mixInitialize"
                    text: qsTranslate("SpeakerMixDialog", "Initialize")
                    onTriggered: Qt.callLater(() => form.editor.promptInitializePreset())
                }
                Ui.QuickMenuChoice {
                    menuFont: menu.font
                    objectName: "mixDelete"
                    text: qsTranslate("SpeakerMixDialog", "Delete")
                    enabled: form.editor.presetIndex > 0
                    onTriggered: Qt.callLater(() => form.editor.promptDeletePreset())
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
            spacing: UiMetrics.controlSpacing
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
                    implicitWidth: Math.ceil(tagLabel.implicitWidth) + 26
                    readonly property color fill: hovered ?
                        (selected ? Theme.accentSubtle : Theme.controlFillHover) : "transparent"
                    contentItem: Ui.ThemedLabel {
                        id: tagLabel
                        text: tag.text
                        font: tag.font
                        horizontalAlignment: Qt.AlignHCenter
                        color: tag.selected ? (tag.hovered ? Theme.accentHover : Theme.accentDefault)
                                                       : Theme.controlForegroundDefault
                    }
                    background: Item {
                        Repeater {
                            model: 2
                            Ui.ControlSurface {
                                required property int index
                                anchors.fill: parent
                                fill: index === 0 ? (tag.hovered ? Theme.controlFillHover : "transparent") : tag.fill
                                stroke: index === 1 && tag.selected ? (tag.hovered ? Theme.accentHover : Theme.controlBorderChecked)
                                                               : Theme.controlBorderDefault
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
        anchors.topMargin: UiMetrics.sectionSpacing
        anchors.bottom: barSlot.top
        anchors.bottomMargin: UiMetrics.sectionSpacing
        width: Math.max(0, parent.width - rowScroll.gutter)
        clip: true
        model: form.sources
        currentIndex: -1
        boundsBehavior: Flickable.StopAtBounds
        Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
            id: rowScroll
            viewport: rows
        }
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
            x: 8; width: UiMetrics.controlHeight; height: rows.height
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
        Ui.RowDropIndicator {
            objectName: "mixDropIndicator"
            parent: rows
            visible: rows.insertion >= 0
            boundaryY: rows.insertion * rows.rowHeight + rows.originY - rows.contentY
            color: Theme.speakerMixDividerDragging
            z: 3
        }
    }
    Item {
        id: barSlot
        objectName: "speakerMixBarSlot"
        anchors.bottom: parent.bottom
        width: parent.width
        height: form.mixBar.implicitHeight
        clip: true
        Ui.ControlSurface {
            anchors.fill: parent
            anchors.margins: form.mixBar.trackInset
            alignFill: true
            fill: Theme.speakerMixTrack
        }
        readonly property var segments: form.mixBar.segments
        Repeater {
            model: barSlot.segments.length
            delegate: Item {
                id: part
                required property int index
                readonly property var segment: barSlot.segments[index]
                x: segment?.bounds.x ?? 0
                y: segment?.bounds.y ?? 0
                width: segment?.bounds.width ?? 0
                height: segment?.bounds.height ?? 0
                readonly property real lineHeight: height / 2
                readonly property real labelInset: 4
                Ui.ControlSurface {
                    anchors.fill: parent
                    anchors.leftMargin: part.index > 0 ? 1 : 0
                    anchors.rightMargin: divider.visible ? 1 : 0
                    visible: width > 0
                    alignFill: true
                    radius: 3
                    fill: part.segment?.color ?? "transparent"
                }
                Ui.ThemedLabel {
                    // Reserve names for segments wider than the track is tall.
                    visible: part.width > part.height
                    width: part.width
                    y: part.labelInset
                    height: part.lineHeight - y
                    text: part.segment?.name ?? ""
                    font.pointSize: UiMetrics.segmentNamePoints
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.speakerMixSegmentText
                }
                Ui.ThemedLabel {
                    visible: part.width >= Math.ceil(implicitWidth) + part.labelInset
                    width: part.width
                    y: part.lineHeight
                    height: part.lineHeight
                    text: (part.segment?.percentage ?? 0).toLocaleString(Qt.locale(), "f", 0) + "%"
                    font.pointSize: UiMetrics.segmentValuePoints
                    horizontalAlignment: Text.AlignHCenter
                    color: Theme.speakerMixSegmentText
                }
                PixelAlignedRect {
                    id: divider
                    parent: barSlot
                    z: 1
                    visible: part.index + 1 < barSlot.segments.length
                    x: part.x + part.width - width / 2
                    width: 4
                    height: barSlot.height
                    color: part.segment?.dragging ? Theme.speakerMixDividerDragging : Theme.speakerMixDivider
                }
            }
        }
    }

}
