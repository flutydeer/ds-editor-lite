pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import "ScreenGeometry.js" as Geometry

Item {
    id: form
    required property QtObject dialog
    readonly property font controlFont: dialog.summary.description.font
    readonly property int statusIconSize: dialog.statusIconSize
    readonly property bool hasChoice: dialog.checkBoxText.length > 0
    readonly property int messageBottomMargin: dialog.summary.description.text.length
                                                ? dialog.messageBottomMargin : 0
    readonly property real detailControlsHeight: dialog.detailedText.length > 0
        ? 12 + detailsToggle.height + (dialog.detailsExpanded ? 12 + report.height : 0) : 0
    readonly property point origin: Geometry.screenOrigin(form, form.Window.contentItem, Qt.point(0, 0))

    Connections {
        target: form.dialog
        function onMeasureRequested() {
            const width = Math.max(Math.ceil(footer.preferredWidth()),
                                   (form.hasChoice ? Math.ceil(choice.implicitWidth) : 0) + 24)
            const choiceHeight = form.hasChoice ? 12 + Math.ceil(choice.implicitHeight)
                                                : form.messageBottomMargin
            form.dialog.applyContentSize(width, choiceHeight + Math.ceil(form.detailControlsHeight)
                                        + footer.reservedHeight)
        }
        function onPresented() { footer.prepareForShow() }
    }
    Flickable {
        id: details
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: footer.top
        clip: true
        contentWidth: width
        readonly property real summaryHeight: Math.max(header.height,
            form.statusIconSize > 0 ? statusIcon.y + statusIcon.height : 0)
        readonly property real summaryAndChoiceHeight: summaryHeight
            + (form.hasChoice ? 12 + choice.height : form.messageBottomMargin)
        contentHeight: summaryAndChoiceHeight + form.detailControlsHeight
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        PixelAlignedImage {
            id: statusIcon
            objectName: "messageStatusIcon"
            x: 12
            y: 12
            width: form.statusIconSize
            height: width
            visible: width > 0
            source: form.dialog.statusIconSource
            originRoot: form
            rootOrigin: form.origin
        }
        DialogHeader {
            id: header
            x: form.statusIconSize > 0 ? form.statusIconSize + 8 : 0
            width: details.width - x
            height: implicitHeight
            summary: form.dialog.summary
            windowOrigin: Geometry.screenOrigin(header, form, form.origin)
        }
        DialogCheckBox {
            id: choice
            x: 12
            y: details.summaryHeight + 12
            visible: form.hasChoice
            width: Math.max(0, details.width - 24)
            height: implicitHeight
            text: form.dialog.checkBoxText
            onCheckedChanged: form.dialog.choiceChecked = checked
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
        }
        ThemedTextButton {
            id: detailsToggle
            objectName: "messageDetailsToggle"
            x: 12
            y: details.summaryAndChoiceHeight + 12
            visible: form.dialog.detailedText.length > 0
            text: form.dialog.detailsExpanded ? qsTranslate("MessageDialog", "Hide Details...")
                                       : qsTranslate("MessageDialog", "Show Details...")
            font: form.controlFont
            originRoot: form
            rootOrigin: form.origin
            underlyingColor: Theme.surfaceWindow
            focusPolicy: Qt.StrongFocus
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: form.dialog.setDetailsExpanded(!form.dialog.detailsExpanded)
        }
        Loader {
            id: report
            x: 12
            y: detailsToggle.y + detailsToggle.height + 12
            width: Math.max(0, details.width - 24)
            height: 100
            active: form.dialog.detailedText.length > 0 && form.dialog.detailsExpanded
            sourceComponent: FormScrollView {
                background: Rectangle {
                    radius: 4
                    color: Theme.surfaceInput
                    border.color: Theme.controlBorderDefault
                }
                Basic.TextArea {
                    id: textArea
                    objectName: "messageDetails"
                    font: form.controlFont
                    text: form.dialog.detailedText
                    textFormat: TextEdit.PlainText
                    renderType: TextEdit.NativeRendering
                    color: Theme.controlForegroundDefault
                    selectionColor: Theme.selectionTextFill
                    selectedTextColor: Theme.selectionText
                    wrapMode: TextEdit.Wrap
                    readOnly: true
                    selectByMouse: true
                    TextEditContext { editor: textArea }
                    padding: 8
                    background: null
                }
            }
        }
    }
    DialogCommandBar {
        id: footer
        definitions: form.dialog.commands
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        controlFont: form.controlFont
        originRoot: form
        rootOrigin: form.origin
        onChosen: commandId => form.dialog.choose(commandId)
    }
}
