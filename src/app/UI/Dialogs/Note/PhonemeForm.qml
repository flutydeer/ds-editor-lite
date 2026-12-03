pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic

Item {
    id: form
    required property var controller
    required property font controlFont
    required property string noteLanguage
    required property var languageCodes
    required property int formSpacing
    readonly property var colors: controller.dialogColors
    implicitWidth: 400
    implicitHeight: 192 + formSpacing + 28

    component FormButton: ThemedTextButton {
        colors: form.colors
        originRoot: form
        underlyingColor: form.colors["surface.input"]
        font: form.controlFont
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: form.formSpacing
        ListView {
            id: phones
            objectName: "phonemeRows"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: form.controller.phones
            Accessible.role: Accessible.List
            Basic.ScrollBar.vertical: Basic.ScrollBar {}
            delegate: Item {
                id: phone
                required property int index
                required property var model
                width: ListView.view.width
                height: 32
                function openMenu(position: point) {
                    if (!rowMenu.visible) {
                        rowMenu.phoneIndex = index
                        rowMenu.popup(phone, position)
                    }
                }
                Basic.ContextMenu.onRequested: point => phone.openMenu(point)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: eventPoint => phone.openMenu(eventPoint.position)
                }
                HoverHandler { id: hover }
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: hover.hovered ? form.colors["control.fill.default"] : "transparent"
                }
                RowLayout {
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.right: actions.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    ThemedChoice {
                        id: language
                        objectName: "phoneLanguage"
                        Layout.fillWidth: true
                        Layout.preferredWidth: implicitWidth + 6
                        Layout.maximumWidth: implicitWidth + 6
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: 24
                        colors: form.colors
                        originRoot: form
                        underlyingColor: form.colors["surface.input"]
                        font: form.controlFont
                        model: form.controller.languageLabels
                        currentIndex: form.languageCodes.indexOf(phone.model.language)
                        onActivated: row => phone.model.language = form.languageCodes[row]
                        maximumPopupHeight: 360
                        popupType: Basic.Popup.Window
                        Accessible.name: qsTranslate("PhonemeEditorDialog", "Language")
                    }
                    ThemedTextField {
                        objectName: "phoneName"
                        Layout.preferredWidth: 80
                        Layout.minimumWidth: 80
                        Layout.preferredHeight: 24
                        colors: form.colors
                        originRoot: form
                        underlyingColor: form.colors["surface.input"]
                        font: form.controlFont
                        text: phone.model.phoneName
                        onTextEdited: phone.model.phoneName = text
                        Accessible.name: qsTranslate("PhonemeEditorDialog", "Phoneme")
                    }
                    DialogCheckBox {
                        objectName: "phoneOnset"
                        text: qsTranslate("PhonemeNameItemView", "Onset")
                        colors: form.colors
                        originRoot: form
                        font: form.controlFont
                        checked: phone.model.isOnset
                        onToggled: phone.model.isOnset = checked
                    }
                    Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
                }
                Row {
                    id: actions
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    FormButton {
                        objectName: "insertPhone"
                        width: 60; height: 24
                        text: qsTranslate("PhonemeNameItemView", "Insert")
                        onClicked: form.controller.phones.insertBlank(phone.index, phone.model.language)
                    }
                    FormButton {
                        objectName: "deletePhone"
                        width: 60; height: 24
                        text: qsTranslate("PhonemeNameItemView", "Delete")
                        onClicked: form.controller.phones.removeItem(phone.index)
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
