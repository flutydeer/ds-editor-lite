import QtQuick
import DsEditor.Controls
import DsEditor.Theme
import "qrc:/ui" as Ui

Ui.ThemedLabel {
    required property font controlFont
    font.family: controlFont.family
    font.pointSize: UiMetrics.ruleTextPoints
    color: Theme.statusInfo
    wrapMode: Text.WordWrap
}
