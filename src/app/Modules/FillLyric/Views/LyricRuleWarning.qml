pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

FocusScope {
    id: warning
    required property QtObject dialog
    required property font controlFont
    required property string message
    property point rootOrigin
    readonly property var colors: dialog.dialogColors
    signal acknowledged()
    implicitWidth: 420
    implicitHeight: Math.max(108, Math.min(280, text.implicitHeight + 70))
    Keys.onReturnPressed: warning.acknowledged()
    Keys.onEnterPressed: warning.acknowledged()

    Rectangle { anchors.fill: parent; color: warning.colors["surface.window"] }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10
        Basic.ScrollView {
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
                color: warning.colors["text.primary"]
                wrapMode: Text.Wrap
                renderType: Text.NativeRendering
            }
        }
        Ui.ThemedTextButton {
            objectName: "dismissLyricRuleWarning"
            Layout.alignment: Qt.AlignRight
            text: qsTranslate("QPlatformTheme", "OK")
            colors: warning.colors
            font: warning.controlFont
            originRoot: warning
            rootOrigin: warning.rootOrigin
            underlyingColor: warning.colors["surface.window"]
            minimumLabelWidth: 60
            focus: true
            onClicked: warning.acknowledged()
        }
    }
}
