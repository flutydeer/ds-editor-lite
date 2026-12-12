pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui
import "qrc:/ui/ScreenGeometry.js" as Geometry

FocusScope {
    id: form
    required property QtObject editor
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property color optionIconColor
    readonly property point rootOrigin: Geometry.screenOrigin(form, form.Window.contentItem, Qt.point(0, 0))
    readonly property color surface: Theme.surfaceWindow
    implicitWidth: actions.implicitWidth
    implicitHeight: 350
    component FormButton: Ui.ThemedTextButton {
        font: form.controlFont
        originRoot: form; rootOrigin: form.rootOrigin
        underlyingColor: form.surface
    }
    component ActionButton: FormButton {
        Layout.fillWidth: true
        Layout.minimumWidth: contentItem.implicitWidth + leftPadding + rightPadding
        Layout.maximumWidth: implicitWidth
    }
    component Label: Ui.ScreenLabel {
        font: form.controlFont
        color: Theme.textPrimary
        backgroundColor: form.surface
        originRoot: form; rootOrigin: form.rootOrigin
        height: implicitHeight; width: implicitWidth
    }
    FontMetrics { id: metrics; font: form.controlFont }
    component Choice: Ui.ThemedChoice {
        implicitWidth: Math.round(Math.max(...model.map(label => metrics.boundingRect(label).width))) + 48
        font: form.controlFont
        originRoot: form; rootOrigin: form.rootOrigin
        underlyingColor: form.surface
    }
    Rectangle { anchors.fill: parent; color: form.surface }
    RowLayout {
        id: actions
        width: parent.width
        // Set the button gaps explicitly so the stretch adds no extra spacing.
        spacing: 0
        ActionButton {
            objectName: "lyricImportLrc"
            text: qsTranslate("LyricInputItem", "Import Lrc")
            onClicked: form.editor.onBtnImportLrcClicked()
        }
        ActionButton {
            Layout.leftMargin: 6
            objectName: "lyricReread"
            text: qsTranslate("LyricInputItem", "Reread Note")
            onClicked: form.editor.reReadNoteRequested()
        }
        Item { Layout.fillWidth: true }
        ActionButton {
            Layout.leftMargin: 6
            objectName: "lyricTogglePreview"
            text: form.editor.previewText
            onClicked: form.editor.lyricPrevRequested()
        }
    }
    Ui.ScreenControlShape {
        id: textFrame
        anchors.top: actions.bottom; anchors.topMargin: 6
        anchors.bottom: countRow.top; anchors.bottomMargin: 6
        width: parent.width
        originRoot: form; rootOrigin: form.rootOrigin
        fill: Theme.surfaceInput; stroke: Theme.controlBorderDefault
        Ui.FormScrollView {
            id: scroll
            anchors.fill: parent
            anchors.margins: 3
            Basic.TextArea {
                id: input
                objectName: "lyricInput"
                Accessible.name: qsTranslate("LyricInputItem", "Please input lyric here.")
                placeholderText: qsTranslate("LyricInputItem", "Please input lyric here.")
                placeholderTextColor: Theme.textSecondary
                font.family: form.controlFont.family
                font.pointSize: form.editor.fontSize
                color: Theme.textPrimary
                selectionColor: Theme.selectionTextFill; selectedTextColor: Theme.selectionText
                background: null
                padding: 4
                leftPadding: padding
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                renderType: Text.NativeRendering
                selectByMouse: true
                Ui.TextEditContext { editor: input }
                text: form.editor.lyricText
                onTextChanged: if (form.editor.lyricText !== text) form.editor.lyricText = text
                WheelHandler {
                    acceptedModifiers: Qt.ControlModifier
                    onWheel: event => { form.editor.zoomText(event.angleDelta.y / 120); event.accepted = true }
                }
            }
        }
    }
    Item {
        id: countRow
        width: parent.width
        anchors.bottom: optionsHeader.top; anchors.bottomMargin: 6
        height: Math.max(count.implicitHeight, form.editor.toTableVisible ? 20 : 0)
        Label { id: count; anchors.top: parent.top; anchors.bottom: parent.bottom; text: form.editor.noteCount }
        FormButton {
            id: toPreview
            objectName: "lyricToPreview"
            anchors.right: parent.right
            visible: form.editor.toTableVisible
            width: 40; height: 20; text: ">>"
            Ui.HoverToolTip {
                text: qsTranslate("LyricInputItem", "split lyric to preview dialog")
                pressed: toPreview.down
            }
            onClicked: form.editor.toTableRequested()
        }
    }
    Item {
        id: optionsHeader
        anchors.bottom: optionsPanel.visible ? optionsPanel.top : parent.bottom
        anchors.bottomMargin: optionsPanel.visible ? 6 : 0
        width: parent.width; height: 20
        Label { anchors.top: parent.top; anchors.bottom: parent.bottom; text: qsTranslate("LyricInputItem", "Fill-in Options:") }
        FormButton {
            id: toggleOptions
            objectName: "lyricOptions"
            anchors.right: parent.right
            width: 20; height: 20
            Accessible.name: qsTranslate("LyricInputItem", "Fill-in Options:")
            contentItem: Ui.ScreenPixmapIcon {
                glyph: "chevron_down_16_regular"
                nativeSvg: true
                originRoot: form; rootOrigin: form.rootOrigin
                tint: form.optionIconColor
            }
            onClicked: optionsPanel.visible = !optionsPanel.visible
        }
    }
    Item {
        id: optionsPanel
        anchors.bottom: parent.bottom
        width: parent.width; height: options.height + 18
        Column {
            id: options
            x: 9; y: 9
            width: parent.width - 18; spacing: 6
            Item {
                width: parent.width
                height: mode.height
                Label { id: modeLabel; anchors.top: parent.top; anchors.bottom: parent.bottom; text: qsTranslate("LyricInputItem", "Split Mode :") }
                Choice {
                    id: mode
                    anchors.left: modeLabel.right
                    anchors.leftMargin: 6
                    objectName: "lyricSplitMode"
                    Accessible.name: qsTranslate("LyricInputItem", "Split Mode :")
                    model: [qsTranslate("LyricInputItem", "Auto"), qsTranslate("LyricInputItem", "By Char"), qsTranslate("LyricInputItem", "Custom")]
                    currentIndex: form.editor.splitMode
                    onActivated: index => form.editor.splitMode = index
                }
                Ui.ThemedTextField {
                    objectName: "lyricSplitters"
                    anchors.left: mode.right
                    anchors.leftMargin: 6
                    width: Math.max(26, Math.min(85, options.width - x))
                    visible: mode.currentIndex === 2
                    font: form.controlFont
                    originRoot: form; rootOrigin: form.rootOrigin
                    text: form.editor.splitters
                    onTextEdited: form.editor.splitters = text
                }
            }
            Row {
                spacing: 6
                Label { anchors.top: parent.top; anchors.bottom: parent.bottom; text: qsTranslate("LyricInputItem", "Lyric Language :") }
                Choice {
                    id: language
                    readonly property string selectedLanguage: form.editor.languageIds[currentIndex] ?? ""
                    objectName: "lyricLanguage"
                    Accessible.name: qsTranslate("LyricInputItem", "Lyric Language :")
                    model: form.editor.languages
                    currentIndex: form.editor.languageIndex
                    Ui.HoverToolTip {
                        text: qsTranslate("LyricInputItem", "The chosen language ranks first. Characters the lyric engine cannot identify fall back to it.")
                        pressed: language.down || language.popup.visible
                    }
                    onActivated: index => form.editor.chooseLanguage(index)
                }
            }
            Ui.DialogCheckBox {
                id: skip
                objectName: "lyricSkipSlur"
                text: qsTranslate("LyricInputItem", "Skip Slur Note")
                font: form.controlFont
                originRoot: form; rootOrigin: form.rootOrigin
                checked: form.editor.skipSlur
                onClicked: form.editor.skipSlur = checked
            }
        }
    }
}
