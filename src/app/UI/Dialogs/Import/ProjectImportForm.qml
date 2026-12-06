pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: form
    objectName: "projectImportForm"
    focus: true
    required property var controller
    required property bool midi
    required property bool batch
    required property font controlFont
    required property var colors
    required property point rootOrigin
    readonly property int controlSpacing: 6
    readonly property int sectionInset: 9
    readonly property color surface: colors["surface.window"]
    readonly property bool showPreview: midi && !batch
    readonly property int inset: batch ? 0 : sectionInset
    readonly property string encodingText: batch ? qsTranslate("MidiBatchImportDialog", "Encoding:")
                                                 : qsTranslate("MidiConfigPage", "Encoding:")
    readonly property int codecWidth: {
        if (!midi)
            return 0
        const widestLabel = Math.max(0, ...controller.codecOptions.map(
            option => controlMetrics.boundingRect(option.text).width))
        const padding = 8
        const border = 1
        const labelMargin = 1
        const arrowWidth = 28
        return Math.ceil(widestLabel) + 2 * (padding + border + labelMargin) + arrowWidth
    }
    readonly property int choiceHeight: 28
    readonly property int headingHeight: Math.max(16, Math.ceil(controlMetrics.height))
    readonly property int sectionTop: 17 + sectionInset
    readonly property int sectionPadding: sectionTop + sectionInset
    readonly property int previewFrameInset: 3
    readonly property int previewTextPadding: 4
    readonly property int previewMinimumHeight: Math.ceil(controlMetrics.height)
        + 2 * (previewFrameInset + previewTextPadding)
    readonly property int previewPreferredMinimumHeight: Math.max(66,
        previewMinimumHeight + 2 * Math.ceil(controlMetrics.lineSpacing))
    // The track view and lyrics preview use the standard scroll area size hint.
    readonly property int scrollAreaPreferredHeight: 192
    readonly property real minimumWidth: Math.max(244,
        optionFields.implicitWidth + 2 * (inset + options.inset))
    readonly property real minimumHeight: 2 * inset + options.height
        + (midi ? choiceHeight + controlSpacing : 0)
        + (batch ? 0 : tracks.minimumHeight + controlSpacing)
        + (showPreview ? previewMinimumHeight + sectionPadding + controlSpacing : 0)
    readonly property real preferredMinimumHeight: showPreview ? minimumHeight
        + trackList.preferredMinimumHeight - trackList.minimumHeight
        + previewPreferredMinimumHeight - previewMinimumHeight : minimumHeight
    implicitWidth: Math.max(minimumWidth, showPreview
        ? (encoding.item?.implicitWidth ?? 0) + 2 * inset : batch ? 318 : 422)
    implicitHeight: minimumHeight + (batch ? 8
        : Math.max(0, scrollAreaPreferredHeight - trackList.minimumHeight)
          + (showPreview ? Math.max(0, scrollAreaPreferredHeight - previewMinimumHeight) : 0))

    FontMetrics { id: controlMetrics; font: form.controlFont }

    component Check: DialogCheckBox {
        height: implicitHeight
        font: form.controlFont
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
    }

    component Section: Item {
        id: section
        property string title
        readonly property int inset: title.length ? form.sectionInset : 0
        default property alias contents: body.data
        ScreenLabel {
            id: heading
            x: 2
            width: Math.min(implicitWidth, Math.max(0, section.width - x))
            height: form.headingHeight
            visible: section.title.length > 0
            text: section.title
            font: form.controlFont
            color: form.colors["text.primary"]
            backgroundColor: form.surface
            originRoot: form
            rootOrigin: form.rootOrigin
        }
        Rectangle {
            x: heading.x + heading.width + 2
            y: 8
            width: Math.max(0, section.width - x)
            height: 1
            visible: heading.visible
            color: form.colors["border.default"]
        }
        Item {
            id: body
            anchors.fill: parent
            anchors.margins: section.inset
            anchors.topMargin: heading.visible ? form.sectionTop : 0
        }
    }

    Loader {
        id: encoding
        x: form.inset
        y: form.inset
        width: form.width - 2 * x
        height: active ? form.choiceHeight : 0
        active: form.midi
        sourceComponent: RowLayout {
            spacing: form.controlSpacing
            ScreenLabel {
                id: encodingLabel
                text: form.encodingText
                font: form.controlFont
                color: form.colors["text.primary"]
                backgroundColor: form.surface
                originRoot: form
                rootOrigin: form.rootOrigin
            }
            ThemedChoice {
                objectName: "projectImportEncoding"
                Layout.fillWidth: true
                implicitWidth: form.codecWidth
                font: form.controlFont
                colors: form.colors
                originRoot: form
                rootOrigin: form.rootOrigin
                underlyingColor: form.surface
                model: form.controller.codecOptions
                textRole: "text"
                valueRole: "value"
                currentValue: form.controller.selectedCodecIndex
                onActivated: index => form.controller.selectCodec(index)
                wheelEnabled: true
                maximumPopupHeight: Math.min(360, spaceForPopup)
                popupType: Basic.Popup.Item
                Accessible.name: encodingLabel.text
                Keys.onPressed: event => {
                    if (popup.visible || (event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter))
                        return
                    event.accepted = true
                    form.Window.window.accept()
                }
            }
        }
    }

    Section {
        id: tracks
        x: form.inset
        width: form.width - 2 * x
        y: encoding.y + encoding.height + (encoding.active ? form.controlSpacing : 0)
        height: (form.showPreview ? preview.y : options.y) - y - form.controlSpacing
        readonly property real minimumHeight: form.sectionPadding + all.height
            + form.controlSpacing + trackList.minimumHeight
        visible: !form.batch
        title: form.midi ? qsTranslate("MidiConfigPage", "Track Selector")
                         : qsTranslate("DspxConfigPage", "Track Selector")
        Check {
            id: all
            objectName: "projectImportSelectAll"
            width: implicitWidth
            text: form.midi ? qsTranslate("MidiConfigPage", "Select All")
                            : qsTranslate("DspxConfigPage", "Select All")
            tristate: true
            checkState: form.controller.selectAllState
            nextCheckState: function() {
                form.controller.toggleAllTracks()
                return form.controller.selectAllState
            }
        }
        ProjectImportTrackList {
            id: trackList
            anchors.top: all.bottom
            anchors.topMargin: form.controlSpacing
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            importForm: form
        }
    }

    Loader {
        id: preview
        x: form.inset
        width: form.width - 2 * x
        anchors.bottom: options.top
        anchors.bottomMargin: form.controlSpacing
        height: active ? form.sectionPadding + textHeight : 0
        active: form.showPreview
        // The 2:1 split includes each section's heading and margins.
        readonly property real availableSectionsHeight: options.y - tracks.y - 2 * form.controlSpacing
        readonly property real availableTextHeight: availableSectionsHeight - tracks.minimumHeight
            - form.sectionPadding
        readonly property real preferredTextHeight: Math.min(form.previewPreferredMinimumHeight,
            availableTextHeight - trackList.preferredMinimumHeight + trackList.minimumHeight)
        readonly property real textHeight: Math.max(form.previewMinimumHeight, Math.min(availableTextHeight,
            Math.max(preferredTextHeight, Math.round(availableSectionsHeight / 3) - form.sectionPadding)))
        sourceComponent: Section {
            title: qsTranslate("MidiConfigPage", "Lyrics Preview")
            ScreenControlShape {
                anchors.fill: parent
                originRoot: form
                rootOrigin: form.rootOrigin
                fill: form.colors["surface.input"]
                stroke: form.colors["control.border.default"]
                radius: 4
                Basic.ScrollView {
                    id: scroll
                    anchors.fill: parent
                    anchors.margins: form.previewFrameInset
                    contentWidth: availableWidth
                    clip: true
                    Basic.ScrollBar.horizontal.policy: Basic.ScrollBar.AlwaysOff
                    Basic.TextArea {
                        id: lyrics
                        objectName: "projectImportLyricsPreview"
                        Accessible.name: qsTranslate("MidiConfigPage", "Lyrics Preview")
                        font: form.controlFont
                        readOnly: true
                        selectByMouse: true
                        TextEditContext { editor: lyrics }
                        wrapMode: TextEdit.Wrap
                        textFormat: TextEdit.PlainText
                        renderType: Text.NativeRendering
                        text: form.controller.lyricsPreview
                        placeholderText: form.controller.currentTrack < 0
                            ? qsTranslate("MidiConfigPage", "Select a track to preview its lyrics")
                            : qsTranslate("MidiConfigPage", "No lyrics in current track")
                        color: form.colors["text.primary"]
                        placeholderTextColor: form.colors["text.secondary"]
                        selectionColor: form.colors["selection.textFill"]
                        selectedTextColor: form.colors["selection.text"]
                        background: null
                        padding: form.previewTextPadding
                        leftPadding: padding
                        onTextChanged: {
                            if (scroll.contentItem)
                                scroll.contentItem.contentY = 0
                        }
                    }
                }
            }
        }
    }

    Section {
        id: options
        x: form.inset
        y: form.batch ? encoding.y + encoding.height + form.controlSpacing
                     : form.height - form.inset - height
        width: form.width - 2 * x
        height: optionFields.implicitHeight + (form.batch ? 0 : form.sectionPadding)
        title: form.batch ? "" : form.midi ? qsTranslate("MidiConfigPage", "Options")
                                           : qsTranslate("DspxConfigPage", "Options")
        Column {
            id: optionFields
            spacing: form.controlSpacing
            Check {
                objectName: "projectImportSeparateChannels"
                visible: form.showPreview
                text: qsTranslate("MidiConfigPage", "Separate MIDI channels")
                checked: form.showPreview && form.controller.separateMidiChannels
                onToggled: form.controller.separateMidiChannels = checked
            }
            Check {
                objectName: "projectImportTempo"
                text: form.batch ? qsTranslate("MidiBatchImportDialog", "Import tempo")
                                 : form.midi ? qsTranslate("MidiConfigPage", "Import tempo")
                                             : qsTranslate("DspxConfigPage", "Import tempo")
                checked: form.controller.importTempo
                onToggled: form.controller.importTempo = checked
            }
            Check {
                objectName: "projectImportTimeSignature"
                text: form.batch ? qsTranslate("MidiBatchImportDialog", "Import time signature")
                                 : form.midi ? qsTranslate("MidiConfigPage", "Import time signature")
                                             : qsTranslate("DspxConfigPage", "Import time signature")
                checked: form.controller.importTimeSignature
                onToggled: form.controller.importTimeSignature = checked
            }
        }
    }
}
