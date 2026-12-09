pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

FocusScope {
    id: form
    objectName: "phonemeForm"
    focus: true
    required property var controller
    required property font controlFont
    required property string noteLanguage
    required property var languageCodes
    required property point rootOrigin
    readonly property int formSpacing: 6
    readonly property int preferredRowButtonWidth: 60
    readonly property int rowButtonInset: 1
    readonly property string insertText: qsTranslate("PhonemeNameItemView", "Insert")
    readonly property string deleteText: qsTranslate("PhonemeNameItemView", "Delete")
    readonly property real insertButtonWidth: rowButtonWidth(insertMetrics)
    readonly property real deleteButtonWidth: rowButtonWidth(deleteMetrics)
    readonly property var colors: controller.dialogColors
    implicitWidth: 400 + insertButtonWidth + deleteButtonWidth - 2 * preferredRowButtonWidth
    implicitHeight: 192 + formSpacing + 28
    FontMetrics { id: fontMetrics; font: form.controlFont }
    TextMetrics { id: insertMetrics; font: form.controlFont; text: form.insertText }
    TextMetrics { id: deleteMetrics; font: form.controlFont; text: form.deleteText }
    readonly property int languageLabelWidth: Math.ceil(controller.languageLabels.reduce(
        (width, name) => Math.max(width, fontMetrics.advanceWidth(name)), 0))
    readonly property int languageWidth: languageLabelWidth + 52

    function rowButtonWidth(metrics: TextMetrics): real {
        const textWidth = Math.max(metrics.advanceWidth, metrics.boundingRect.width)
        return Math.max(preferredRowButtonWidth, Math.ceil(textWidth) + 2 * rowButtonInset)
    }

    component FormButton: ThemedTextButton {
        colors: form.colors
        originRoot: form
        rootOrigin: form.rootOrigin
        underlyingColor: form.colors["surface.window"]
        underlay: outlined ? "transparent" : fill
        font: form.controlFont
        outlined: false
    }
    component RowButton: FormButton {
        height: 24
        horizontalPadding: form.rowButtonInset
        outlined: true
        clipLabel: true
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: form.formSpacing
        FormScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            colors: form.colors
            ListView {
                id: phones
                objectName: "phonemeRows"
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: form.controller.phones
                Accessible.role: Accessible.List
                delegate: Item {
                    id: phone
                    required property int index
                    required property var model
                    width: ListView.view.width
                    height: 32
                    Accessible.role: Accessible.ListItem
                    Accessible.name: model.phoneName || qsTranslate("PhonemeEditorDialog", "Phoneme")
                    function openMenu(position: point) {
                        if (!rowMenu.visible) {
                            rowMenu.phoneIndex = index
                            rowMenu.popup(phone, position)
                        }
                    }
                    Basic.ContextMenu.onRequested: point => phone.openMenu(point)
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Menu ||
                            (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
                            openMenu(Qt.point(width / 2, height / 2))
                            event.accepted = true
                        }
                    }
                    HoverHandler { id: hover }
                    Rectangle {
                        anchors.fill: parent
                        radius: 6
                        color: hover.hovered ? form.colors["control.fill.default"] : "transparent"
                    }
                    Row {
                        id: fields
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        width: Math.max(0, Math.min(actions.x - x - spacing,
                                        form.languageWidth + 80 + onset.implicitWidth + 2 * spacing))
                        readonly property real inputWidth: Math.max(0, width - onset.implicitWidth - 2 * spacing)
                        ThemedChoice {
                            id: language
                            objectName: "phoneLanguage"
                            width: fields.inputWidth - nameField.width
                            height: 24
                            colors: form.colors
                            originRoot: form
                            rootOrigin: form.rootOrigin
                            underlyingColor: form.colors["surface.window"]
                            font: form.controlFont
                            model: form.controller.languageLabels
                            currentIndex: form.languageCodes.indexOf(phone.model.language)
                            onActivated: row => phone.model.language = form.languageCodes[row]
                            maximumPopupHeight: Math.min(360, spaceForPopup)
                            popup.width: Math.max(language.width, form.languageWidth)
                            popupType: Basic.Popup.Item
                            Accessible.name: qsTranslate("PhonemeEditorDialog", "Language")
                        }
                        ThemedTextField {
                            id: nameField
                            objectName: "phoneName"
                            readonly property real spaceAfterLanguage: fields.inputWidth - form.languageLabelWidth
                                                                      - language.leftPadding - language.rightPadding
                            width: Math.min(fields.inputWidth, Math.max(48, Math.min(80, spaceAfterLanguage)))
                            height: 24
                            colors: form.colors
                            originRoot: form
                            rootOrigin: form.rootOrigin
                            underlyingColor: form.colors["surface.window"]
                            font: form.controlFont
                            text: phone.model.phoneName
                            onTextEdited: phone.model.phoneName = text
                            Accessible.name: qsTranslate("PhonemeEditorDialog", "Phoneme")
                        }
                        Item {
                            width: onset.implicitWidth
                            height: 24
                            DialogCheckBox {
                                id: onset
                                objectName: "phoneOnset"
                                y: Math.floor((parent.height - height) / 2)
                                text: qsTranslate("PhonemeNameItemView", "Onset")
                                colors: form.colors
                                originRoot: form
                                rootOrigin: form.rootOrigin
                                font: form.controlFont
                                checked: phone.model.isOnset
                                onToggled: phone.model.isOnset = checked
                            }
                        }
                    }
                    Row {
                        id: actions
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        RowButton {
                            objectName: "insertPhone"
                            implicitWidth: form.insertButtonWidth
                            text: form.insertText
                            onClicked: form.controller.phones.insertBlank(phone.index, phone.model.language)
                        }
                        RowButton {
                            objectName: "deletePhone"
                            implicitWidth: form.deleteButtonWidth
                            text: form.deleteText
                            onClicked: form.controller.phones.removeItem(phone.index)
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: form.formSpacing
            FormButton {
                objectName: "addPhone"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTranslate("PhonemeEditorDialog", "Add Phone")
                onClicked: {
                    form.controller.phones.insertBlank(phones.count, form.noteLanguage)
                    phones.forceLayout()
                    phones.positionViewAtEnd()
                }
            }
            FormButton {
                objectName: "resetPhones"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                text: qsTranslate("PhonemeEditorDialog", "Reset Phones")
                enabled: form.controller.edited
                onClicked: form.controller.resetPhones()
            }
        }
    }
    QuickActionMenu {
        id: rowMenu
        objectName: "phoneRowMenu"
        property int phoneIndex: -1
        colors: form.colors
        controlFont: form.controlFont
        function insert(offset: int) {
            const row = phones.itemAtIndex(phoneIndex)
            if (row)
                form.controller.phones.insertBlank(phoneIndex + offset, row.model.language)
        }
        QuickMenuChoice {
            text: qsTranslate("PhonemeEditorDialog", "Insert Above")
            colors: form.colors; menuFont: form.controlFont
            onTriggered: rowMenu.insert(0)
        }
        QuickMenuChoice {
            text: qsTranslate("PhonemeEditorDialog", "Insert Below")
            colors: form.colors; menuFont: form.controlFont
            onTriggered: rowMenu.insert(1)
        }
        QuickMenuChoice {
            text: qsTranslate("PhonemeNameItemView", "Delete")
            colors: form.colors; menuFont: form.controlFont
            onTriggered: form.controller.phones.removeItem(rowMenu.phoneIndex)
        }
    }
}
