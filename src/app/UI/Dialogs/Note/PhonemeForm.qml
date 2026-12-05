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
    readonly property var colors: controller.dialogColors
    implicitWidth: 400
    implicitHeight: 192 + formSpacing + 28
    FontMetrics { id: fontMetrics; font: form.controlFont }
    readonly property int languageWidth: Math.ceil(controller.languageLabels.reduce(
        (width, name) => Math.max(width, fontMetrics.advanceWidth(name)), 0)) + 52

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
        width: 60
        height: 24
        leftPadding: 13
        rightPadding: 13
        outlined: true
        clipLabel: true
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
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    width: Math.max(0, Math.min(actions.x - x - spacing,
                                    form.languageWidth + 80 + onset.implicitWidth + 2 * spacing))
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredWidth: form.languageWidth
                        Layout.minimumWidth: 0
                        Layout.preferredHeight: 24
                        ThemedChoice {
                            objectName: "phoneLanguage"
                            width: form.languageWidth
                            height: parent.height
                            colors: form.colors
                            originRoot: form
                            rootOrigin: form.rootOrigin
                            underlyingColor: form.colors["surface.window"]
                            font: form.controlFont
                            model: form.controller.languageLabels
                            currentIndex: form.languageCodes.indexOf(phone.model.language)
                            onActivated: row => phone.model.language = form.languageCodes[row]
                            maximumPopupHeight: Math.min(360, spaceForPopup)
                            popupType: Basic.Popup.Item
                            Accessible.name: qsTranslate("PhonemeEditorDialog", "Language")
                        }
                    }
                    ThemedTextField {
                        objectName: "phoneName"
                        Layout.preferredWidth: 80
                        Layout.minimumWidth: 80
                        Layout.preferredHeight: 24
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
                        Layout.preferredWidth: onset.implicitWidth
                        Layout.preferredHeight: 24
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
                        text: qsTranslate("PhonemeNameItemView", "Insert")
                        onClicked: form.controller.phones.insertBlank(phone.index, phone.model.language)
                    }
                    RowButton {
                        objectName: "deletePhone"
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
