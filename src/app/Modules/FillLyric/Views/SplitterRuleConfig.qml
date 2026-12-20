pragma ComponentBehavior: Bound
import QtQuick
import DsEditor.Theme
import DsEditor.Controls
import QtQuick.Layouts
import "qrc:/ui" as Ui

Ui.LyricRuleConfig {
    id: page
    objectName: "SplitterConfigTab"
    description: qsTranslate("FillLyric::SplitterConfigTab",
                             "Splitter rules only affect Auto split mode. Regexes are applied in list order from top to bottom.")
    applyText: qsTranslate("FillLyric::SplitterConfigTab", "Apply")
    testText: qsTranslate("FillLyric::SplitterConfigTab", "Test >>")
    testTip: qsTranslate("FillLyric::SplitterConfigTab", "Jump to Test tab to preview split/tag results")

    component Caption: Ui.ThemedLabel {
        Layout.preferredWidth: implicitWidth
        Layout.preferredHeight: implicitHeight
        font: page.controlFont
        color: Theme.textPrimary
    }

    details: ColumnLayout {
        spacing: UiMetrics.controlSpacing
        Caption {
            Layout.fillWidth: true
            visible: !page.editor.canRemove
            text: page.editor.ruleTitle
        }
        RowLayout {
            spacing: UiMetrics.controlSpacing
            visible: page.editor.canRemove
            Caption {
                id: nameCaption
                text: qsTranslate("FillLyric::SplitterDetailPanel", "Name:")
            }
            Ui.ThemedTextField {
                objectName: "splitterRuleName"
                Layout.fillWidth: true
                Accessible.name: nameCaption.text
                font: page.controlFont
                text: page.editor.ruleTitle
                onTextEdited: page.editor.setRuleName(text)
            }
        }
        Caption {
            id: patternCaption
            Layout.fillWidth: true
            text: page.editor.canRemove
                  ? qsTranslate("FillLyric::SplitterDetailPanel", "Regexes (one RE2 pattern per line):")
                  : qsTranslate("FillLyric::SplitterDetailPanel", "Regexes:")
        }
        Ui.RuleTextArea {
            Layout.fillWidth: true
            Layout.fillHeight: true
            controlFont: page.controlFont
            editorName: "splitterRulePatterns"
            accessibleName: patternCaption.text
            readOnly: !page.editor.canRemove
            text: page.editor.regexText
            onEdited: value => page.editor.setRulePatterns(value)
        }
        Ui.RuleHint {
            Layout.fillWidth: true
            controlFont: page.controlFont
            text: page.editor.canRemove
                  ? qsTranslate("FillLyric::SplitterDetailPanel",
                                "Each regex must contain one capture group ().\nMatched and unmatched parts are kept as separate tokens.\nUses RE2 syntax (no backreferences or lookahead).")
                  : qsTranslate("FillLyric::SplitterDetailPanel",
                                "Built-in rules cannot be edited.\nCreate a custom rule and reorder via drag-and-drop if needed.")
        }
    }
}
