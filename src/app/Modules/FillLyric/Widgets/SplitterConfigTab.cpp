#include "SplitterConfigTab.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/FillLyric/Utils/LyricRuleAutomationUtils.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"

#include <re2/re2.h>

#include <algorithm>

namespace FillLyric {
    SplitterConfigTab::SplitterConfigTab(QWidget *parent) : LyricRulePage(parent) {
        setObjectName(QStringLiteral("SplitterConfigTab"));
        loadPage(QStringLiteral("qrc:/ui/SplitterRuleConfig.qml"));
    }

    void SplitterConfigTab::loadFromOption(const FillLyricOption *opt) {
        selectRule(-1);
        QList<RuleItem> available;
        for (const auto &info : TextSplitter::ruleInfoList()) {
            if (info.builtin) {
                available.append({.name = info.name,
                                  .builtin = true,
                                  .enabled = opt->builtinSplitterEnabled.value(info.name, true),
                                  .builtinPatterns = info.regexes});
            }
        }
        for (const auto &custom : opt->customSplitterRules) {
            available.append({.name = custom.name,
                              .enabled = custom.enabled,
                              .customRule = custom});
        }

        QList<RuleItem> ordered;
        ordered.reserve(available.size());
        for (const auto &name : opt->splitterOrder) {
            const auto match = std::ranges::find(available, name, &RuleItem::name);
            if (match != available.end()) {
                ordered.append(std::move(*match));
                available.erase(match);
            }
        }
        ordered.append(std::move(available));
        m_rules.reset(std::move(ordered));
    }

    QAbstractItemModel *SplitterConfigTab::rules() {
        return &m_rules;
    }

    int SplitterConfigTab::currentRow() const {
        return m_currentRow;
    }

    bool SplitterConfigTab::canRemove() const {
        return m_rules.contains(m_currentRow) && !m_rules[m_currentRow].builtin;
    }

    QString SplitterConfigTab::ruleTitle() const {
        if (!m_rules.contains(m_currentRow))
            return {};
        const auto &rule = m_rules[m_currentRow];
        return rule.builtin ? QStringLiteral("%1  (built-in)").arg(rule.name)
                            : rule.customRule.name;
    }

    QString SplitterConfigTab::regexText() const {
        if (!m_rules.contains(m_currentRow))
            return {};
        const auto &rule = m_rules[m_currentRow];
        return (rule.builtin ? rule.builtinPatterns : rule.customRule.regexes).join(u'\n');
    }

    void SplitterConfigTab::selectRule(int row) {
        const int next = m_rules.contains(row) ? row : -1;
        if (next == m_currentRow)
            return;
        m_currentRow = next;
        emit currentRuleChanged();
    }

    void SplitterConfigTab::addRule() {
        const auto name = tr("new-rule");
        selectRule(m_rules.append({
            .name = name,
            .customRule = {.ruleId = createAutomationRuleId(), .name = name, .enabled = true},
        }));
    }

    void SplitterConfigTab::removeRule() {
        if (!canRemove())
            return;
        const int row = m_currentRow;
        selectRule(-1);
        m_rules.remove(row);
    }

    void SplitterConfigTab::moveRule(int from, int to) {
        if (m_rules.move(from, to))
            selectRule(to);
    }

    void SplitterConfigTab::setRuleEnabled(int row, bool enabled) {
        m_rules.setEnabled(row, enabled);
    }

    void SplitterConfigTab::setRuleName(const QString &name) {
        if (!canRemove())
            return;
        const auto trimmed = name.trimmed();
        m_rules[m_currentRow].customRule.name = trimmed;
        m_rules.setName(m_currentRow, trimmed);
    }

    void SplitterConfigTab::setRulePatterns(const QString &patterns) {
        if (!canRemove())
            return;
        auto &regexes = m_rules[m_currentRow].customRule.regexes;
        regexes.clear();
        for (const auto &line : patterns.split(u'\n', Qt::SkipEmptyParts)) {
            const auto trimmed = line.trimmed();
            if (!trimmed.isEmpty())
                regexes.append(trimmed);
        }
    }

    void SplitterConfigTab::applyConfig() {
        RE2::Options options;
        options.set_encoding(RE2::Options::EncodingUTF8);
        options.set_log_errors(false);
        for (int row = 0; row < m_rules.rowCount(); ++row) {
            const auto &item = m_rules[row];
            if (item.builtin)
                continue;
            const auto &rule = item.customRule;
            if (rule.name.trimmed().isEmpty()) {
                selectRule(row);
                showWarning(tr("Error"), tr("Custom rule #%L1 has an empty name.").arg(row + 1));
                return;
            }
            for (const auto &regex : rule.regexes) {
                const RE2 pattern(regex.toStdString(), options);
                if (!pattern.ok()) {
                    selectRule(row);
                    showWarning(tr("Invalid Regex"),
                                tr("Rule \"%1\": regex error in \"%2\": %3")
                                    .arg(rule.name, regex, QString::fromStdString(pattern.error())));
                    return;
                }
            }
        }

        auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime)
            return;
        const auto snapshot = runtime->settings().getSettings();
        if (!snapshot)
            return;
        auto settings = snapshot.get().fillLyric;
        settings.builtinSplitterEnabled.clear();
        settings.customSplitterRules.clear();
        settings.splitterOrder.clear();

        for (const auto &item : m_rules.items()) {
            settings.splitterOrder.append(item.name);
            if (item.builtin) {
                settings.builtinSplitterEnabled[item.name] = item.enabled;
            } else {
                const auto &rule = item.customRule;
                settings.customSplitterRules.append({
                    .ruleId = rule.ruleId,
                    .name = rule.name,
                    .regexes = rule.regexes,
                    .enabled = item.enabled,
                    .order = rule.order,
                });
            }
        }
        if (runtime->settings().updateFillLyric({}, settings))
            emit configChanged();
    }
}
