pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Controls
import "qrc:/ui/ScreenGeometry.js" as Geometry
import DsEditor.Theme
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts
import "qrc:/ui" as Ui

FocusScope {
    id: warning
    required property QtObject dialog
    readonly property font controlFont: ScreenControlStyle.controlFont
    required property string message
    readonly property point rootOrigin: Geometry.sceneOrigin(warning)
    signal acknowledged()
    implicitWidth: 420
    implicitHeight: Math.max(108, Math.min(280, text.implicitHeight + 70))
    Keys.onReturnPressed: warning.acknowledged()
    Keys.onEnterPressed: warning.acknowledged()

    Rectangle { anchors.fill: parent; color: Theme.surfaceWindow }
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
                color: Theme.textPrimary
                wrapMode: Text.Wrap
                renderType: Text.NativeRendering
            }
        }
        Ui.ThemedTextButton {
            objectName: "dismissLyricRuleWarning"
            Layout.alignment: Qt.AlignRight
            text: qsTranslate("QPlatformTheme", "OK")
            font: warning.controlFont
            originRoot: warning
            rootOrigin: warning.rootOrigin
            underlyingColor: Theme.surfaceWindow
            minimumLabelWidth: 60
            focus: true
            onClicked: warning.acknowledged()
        }
    }
}
