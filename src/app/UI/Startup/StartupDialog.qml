pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as Basic
import DsEditor.Controls
import "qrc:/ui" as Ui

FocusScope {
    id: form
    required property var controller
    required property bool handoff
    required property bool confirmation
    required property url icon
    readonly property string message: controller.message
    required property var actionLabels
    readonly property string details: controller.details
    readonly property bool recoveryVisible: controller.recoveryVisible
    readonly property bool canEndPrimary: controller.canEndPrimary
    implicitHeight: layout.implicitHeight
    focus: true

    SystemPalette { id: systemColors }
    SystemPalette { id: disabledColors; colorGroup: SystemPalette.Disabled }
    Binding {
        target: form.controller
        property: "color"
        value: form.handoff ? systemColors.window : systemColors.base
        restoreMode: Binding.RestoreNone
    }
    ScreenRoot { anchors.fill: parent }

    component ActionButton: Basic.Button {
        id: button
        padding: 2
        horizontalPadding: 4
        palette.buttonText: enabled ? systemColors.buttonText : disabledColors.buttonText
        palette.brightText: enabled ? systemColors.buttonText : disabledColors.buttonText
        Accessible.name: ControlStyle.mnemonicText(text)
        background: Rectangle {
            implicitWidth: 73
            implicitHeight: 23
            radius: 2
            color: button.down ? systemColors.midlight
                               : button.hovered ? systemColors.light : systemColors.base
            border.color: button.highlighted || button.visualFocus ? systemColors.highlight
                                                                    : systemColors.midlight
        }
        Keys.onReturnPressed: button.clicked()
        Keys.onEnterPressed: button.clicked()
    }

    ColumnLayout {
        id: layout
        anchors.fill: parent
        spacing: 0

        Basic.Label {
            visible: form.handoff
            Layout.fillWidth: true
            Layout.margins: 11
            Layout.bottomMargin: form.details ? 6 : 11
            text: form.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: systemColors.windowText
        }

        RowLayout {
            visible: !form.handoff || !!form.details
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 11
            Layout.topMargin: form.handoff ? 0 : 11
            Layout.bottomMargin: form.handoff && form.recoveryVisible ? 6 : 11
            spacing: 19
            Image {
                visible: !form.handoff
                Layout.alignment: Qt.AlignTop
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                source: form.icon
                sourceSize.width: width * Screen.devicePixelRatio
                sourceSize.height: height * Screen.devicePixelRatio
            }
            Basic.ScrollView {
                id: messageScroll
                readonly property Ui.ScrollGesture scrolling: Ui.ScrollGesture {
                    viewport: messageScroll.contentItem
                }
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: messageText.implicitHeight
                Layout.maximumHeight: messageText.implicitHeight
                contentWidth: availableWidth
                Basic.ScrollBar.horizontal.policy: Basic.ScrollBar.AlwaysOff
                Ui.ThemedTextArea {
                    id: messageText
                    scrollView: messageScroll
                    padding: 0
                    leftPadding: 0
                    readOnly: true
                    activeFocusOnTab: false
                    text: form.handoff ? form.details : form.message
                    color: systemColors.windowText
                    selectionColor: systemColors.highlight
                    selectedTextColor: systemColors.highlightedText
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            Layout.margins: 11
            Layout.topMargin: 0
            visible: form.handoff && form.recoveryVisible
            spacing: UiMetrics.controlSpacing
            Repeater {
                model: form.actionLabels
                ActionButton {
                    required property string modelData
                    required property int index
                    text: modelData
                    enabled: index !== 3 || form.canEndPrimary
                    onClicked: form.controller.chooseHandoffAction(index)
                }
            }
        }

        Rectangle {
            id: footer
            Layout.fillWidth: true
            visible: !form.handoff
            implicitHeight: commands.implicitHeight + 22
            color: systemColors.window
            PixelAlignedRect {
                edge: Qt.TopEdge
                anchors.left: parent.left
                anchors.right: parent.right
                height: 1 / Screen.devicePixelRatio
                color: systemColors.midlight
            }
            Basic.DialogButtonBox {
                id: commands
                anchors.fill: footer
                anchors.margins: 11
                focus: !form.handoff
                alignment: Qt.AlignRight
                padding: 0
                spacing: 8
                background: null
                standardButtons: form.handoff ? Basic.DialogButtonBox.NoButton
                    : form.confirmation ? Basic.DialogButtonBox.Yes | Basic.DialogButtonBox.Cancel
                                        : Basic.DialogButtonBox.Ok
                defaultStandardButton: form.handoff ? Basic.DialogButtonBox.NoButton
                    : form.confirmation ? Basic.DialogButtonBox.Cancel : Basic.DialogButtonBox.Ok
                delegate: ActionButton {}
                onAccepted: form.controller.dismiss(true)
                onRejected: form.controller.dismiss(false)
            }
        }
        Item { Layout.fillHeight: true }
    }

    Shortcut {
        sequence: "Esc"
        onActivated: form.controller.dismiss(false)
    }
    Keys.onReturnPressed: event => {
        if (!form.handoff) {
            form.controller.dismiss(!form.confirmation)
            event.accepted = true
        }
    }
    Keys.onEnterPressed: event => {
        if (!form.handoff) {
            form.controller.dismiss(!form.confirmation)
            event.accepted = true
        }
    }
}
