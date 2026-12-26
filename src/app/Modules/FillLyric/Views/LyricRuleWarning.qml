pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui
import "qrc:/lite/gui/QtCatalog.js" as QtCatalog

FocusScope {
    id: warning
    required property QtObject dialog
    readonly property font controlFont: ControlStyle.controlFont
    required property string message
    implicitWidth: 420
    implicitHeight: Math.max(108, Math.min(280, text.implicitHeight + 70))
    Keys.onReturnPressed: warning.dialog.accept()
    Keys.onEnterPressed: warning.dialog.accept()

    Rectangle { anchors.fill: parent; color: Theme.surfaceWindow }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10
        Basic.ScrollView {
            id: ruleScroll
            readonly property Ui.ScrollGesture scrolling: Ui.ScrollGesture { viewport: ruleScroll.contentItem }
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            Basic.Label {
                id: text
                objectName: "lyricRuleWarningText"
                width: parent.width
                text: warning.message
                textFormat: Text.PlainText
                font: warning.controlFont
                color: Theme.textPrimary
                wrapMode: Text.Wrap
            }
        }
        Ui.ThemedTextButton {
            objectName: "dismissLyricRuleWarning"
            Layout.alignment: Qt.AlignRight
            text: QtCatalog.button("OK")
            font: warning.controlFont
            minimumLabelWidth: 60
            focus: true
            onClicked: warning.dialog.accept()
        }
    }
}
