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
    readonly property var sources: editor.sources
    readonly property font controlFont: ControlStyle.controlFont
    readonly property int speakerNameWidth: sources.speakerNameWidth(controlFont)
    required property Item mixBar
    Component.onCompleted: {
        mixBar.parent = barSlot
        mixBar.anchors.fill = barSlot
    }
    readonly property color surface: Theme.surfaceWindow
    implicitWidth: 424
    implicitHeight: toolbar.height + tags.height + 3 * UiMetrics.sectionSpacing + 192 + barSlot.height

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
    Row {
        id: toolbar
        width: parent.width
        spacing: UiMetrics.controlSpacing
        Ui.ThemedChoice {
            id: presets
            objectName: "mixPresets"
            width: Math.max(0, toolbar.width - save.width - more.width - 2 * toolbar.spacing)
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
            onClicked: menu.open()
            Ui.ThemedMenu {
                id: menu
                objectName: "mixMenu"
                // Keep the grab in the dialog when a menu action opens a modal prompt.
                popupType: Basic.Popup.Item
                x: more.width - width
                y: more.height
                margins: UiMetrics.tightSpacing
                Ui.QuickMenuChoice {
                    menuFont: menu.font
                    objectName: "mixInitialize"
                    text: qsTranslate("SpeakerMixDialog", "Initialize")
                    onTriggered: form.editor.promptInitializePreset()
                }
                Ui.QuickMenuChoice {
                    menuFont: menu.font
                    objectName: "mixDelete"
                    text: qsTranslate("SpeakerMixDialog", "Delete")
                    enabled: form.editor.presetIndex > 0
                    onTriggered: form.editor.promptDeletePreset()
                }
            }
        }
    }

    Flickable {
        id: tagViewport
        y: toolbar.height + UiMetrics.sectionSpacing
        width: parent.width
        height: Math.min(tags.implicitHeight,
                         Math.max(30, form.height - toolbar.height - barSlot.height - 3 * UiMetrics.sectionSpacing - Math.min(108, form.height / 2)))
        contentWidth: width
        contentHeight: tags.implicitHeight
        clip: true
        Ui.ScrollGesture { viewport: tagViewport }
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
        Ui.ScrollGesture { viewport: rows }
        Basic.ScrollBar.vertical: Ui.ScrollAreaBar {
            id: rowScroll
            viewport: rows
        }
        readonly property int rowHeight: UiMetrics.controlHeight + 2 * UiMetrics.tightSpacing
        readonly property QtObject reorder: form.sources.reorder
        Keys.onEscapePressed: event => {
            event.accepted = reorder.sourceRow >= 0
            if (event.accepted) reorder.cancel()
        }
        Connections {
            target: rows.reorder
            function onScrollRequested(offset) {
                rows.contentY = rows.originY + Math.max(0, Math.min(offset, rows.contentHeight - rows.height))
            }
        }
        delegate: SpeakerMixRow {
            width: rows.width
            height: rows.rowHeight
            editorForm: form
            list: rows
        }
        Ui.ReorderGrip {
            parent: rows
            z: 2
            x: UiMetrics.rowPadding
            width: UiMetrics.gripWidth
            height: rows.height
            view: rows
            reorder: rows.reorder
            rowHeight: rows.rowHeight
            scrollOffset: rows.contentY - rows.originY
            previewTouch: true
            cursorShape: Qt.SizeAllCursor
            onRowPressed: row => {
                rows.currentIndex = row
                rows.forceActiveFocus(Qt.MouseFocusReason)
            }
        }
        Image {
            parent: rows
            z: 2
            visible: rows.reorder.sourceRow >= 0
            source: rows.reorder.previewUrl
            cache: false
            x: rows.reorder.previewOrigin.x
            y: rows.reorder.previewOrigin.y
            width: rows.width
            height: rows.rowHeight
            opacity: 0.65
            Accessible.ignored: true
        }
        Ui.RowDropIndicator {
            objectName: "mixDropIndicator"
            parent: rows
            visible: boundaryY >= 0
            boundaryY: rows.reorder.boundaryY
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
