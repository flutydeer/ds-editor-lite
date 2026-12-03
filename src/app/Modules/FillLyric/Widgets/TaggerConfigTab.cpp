#include "TaggerConfigTab.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/FillLyric/Utils/LyricRuleAutomationUtils.h"
#include "Modules/FillLyric/Utils/TaggerRuleOrder.h"

#include <QCoreApplication>

namespace FillLyric {
    TaggerConfigTab::TaggerConfigTab(QWidget *parent)
        : LyricRulePage(parent), m_knownLanguages(TextTagger::builtinLanguages()) {
        m_entries.setItemRoleNames({
            {TypeRole, "entryType"},
            {TagRole, "entryTag"},
            {ValuesRole, "entryValues"},
            {DiscardRole, "entryDiscard"},
        });
        setObjectName(QStringLiteral("TaggerConfigTab"));
        loadPage(QStringLiteral("qrc:/ui/TaggerRuleConfig.qml"));
    }

    void TaggerConfigTab::loadFromOption(const FillLyricOption *opt) {
        selectRule(-1);
        QList<RuleItem> available;
        QList<TaggerRuleIdentity> identities;
        for (const auto &info : TextTagger::ruleInfoList()) {
            if (!info.builtin)
                continue;
            available.append({.name = info.language,
                              .builtin = true,
                              .enabled = opt->builtinTaggerEnabled.value(info.language, true),
                              .builtinInfo = info});
            identities.append({.language = info.language, .builtin = true});
        }
        for (const auto &rule : opt->customTaggerRules) {
            available.append({.name = rule.language, .enabled = rule.enabled, .customRule = rule});
            identities.append({.language = rule.language, .builtin = false});
        }

        QList<RuleItem> ordered;
        ordered.reserve(available.size());
        for (const int index : TaggerRuleOrder::resolve(opt->taggerOrder, identities))
            ordered.append(std::move(available[index]));
        m_rules.reset(std::move(ordered));
    }

    QAbstractItemModel *TaggerConfigTab::rules() {
        return &m_rules;
    }

    QAbstractItemModel *TaggerConfigTab::entries() {
        return &m_entries;
    }

    QStringList TaggerConfigTab::knownLanguages() const {
        return m_knownLanguages;
    }

    int TaggerConfigTab::currentRow() const {
        return m_currentRow;
    }

    bool TaggerConfigTab::canRemove() const {
        return m_rules.contains(m_currentRow) && !m_rules[m_currentRow].builtin;
    }

    QString TaggerConfigTab::ruleLanguage() const {
        return m_rules.contains(m_currentRow) ? m_rules[m_currentRow].name : QString{};
    }

    QString TaggerConfigTab::builtinEntries() const {
        if (!m_rules.contains(m_currentRow) || canRemove())
            return {};
        QString text;
        const auto &entries = m_rules[m_currentRow].builtinInfo.entries;
        for (int i = 0; i < entries.size(); ++i) {
            const auto &entry = entries.at(i);
            text += QStringLiteral("#%L1  type=%2  tag=%3").arg(i + 1).arg(entry.type, entry.tag);
            if (entry.discard)
                text += QStringLiteral("  ") +
                        QCoreApplication::translate("FillLyric::TaggerDetailPanel", "(discard)");
            text += u'\n';
            for (const auto &value : entry.values)
                text += QStringLiteral("    %1\n").arg(value);
        }
        return text;
    }

    void TaggerConfigTab::selectRule(int row) {
        const int next = m_rules.contains(row) ? row : -1;
        if (next == m_currentRow)
            return;
        saveCurrentEntries();
        m_currentRow = next;
        loadCurrentEntries();
        emit currentRuleChanged();
    }

    void TaggerConfigTab::addRule() {
        const auto language = QStringLiteral("cmn");
        selectRule(m_rules.append({
            .name = language,
            .customRule = {.ruleId = createAutomationRuleId(), .name = language, .language = language},
        }));
    }

    void TaggerConfigTab::removeRule() {
        if (!canRemove())
            return;
        const int row = m_currentRow;
        selectRule(-1);
        m_rules.remove(row);
    }

    void TaggerConfigTab::moveRule(int from, int to) {
        if (!m_rules.contains(from) || !m_rules.contains(to) || from == to)
            return;
        selectRule(from);
        if (m_rules.move(from, to)) {
            m_currentRow = to;
            emit currentRuleChanged();
        }
    }

    void TaggerConfigTab::setRuleEnabled(int row, bool enabled) {
        m_rules.setEnabled(row, enabled);
    }

    void TaggerConfigTab::setRuleLanguage(const QString &language) {
        if (!canRemove())
            return;
        auto &rule = m_rules[m_currentRow].customRule;
        const auto trimmed = language.trimmed();
        if (rule.name.isEmpty() || rule.name == rule.language)
            rule.name = trimmed;
        rule.language = trimmed;
        m_rules.setName(m_currentRow, trimmed);
    }

    QStandardItem *TaggerConfigTab::makeEntry(const CustomTaggerEntry &entry) const {
        auto *item = new QStandardItem;
        item->setData(entry.type, TypeRole);
        item->setData(entry.tag, TagRole);
        item->setData(entry.value.join(u'\n'), ValuesRole);
        item->setData(entry.discard, DiscardRole);
        return item;
    }

    void TaggerConfigTab::loadCurrentEntries() {
        m_entries.removeRows(0, m_entries.rowCount());
        if (canRemove()) {
            QList<QStandardItem *> rows;
            const auto &entries = m_rules[m_currentRow].customRule.entries;
            rows.reserve(entries.size());
            for (const auto &entry : entries)
                rows.append(makeEntry(entry));
            m_entries.invisibleRootItem()->appendRows(rows);
        }
    }

    void TaggerConfigTab::saveCurrentEntries() {
        if (!canRemove())
            return;
        auto &entries = m_rules[m_currentRow].customRule.entries;
        entries.clear();
        for (int row = 0; row < m_entries.rowCount(); ++row) {
            const auto *item = m_entries.item(row);
            auto tag = item->data(TagRole).toString().trimmed();
            auto values = ruleLines(item->data(ValuesRole).toString());
            if (!tag.isEmpty() && !values.isEmpty()) {
                entries.append({
                    .type = item->data(TypeRole).toString(),
                    .value = std::move(values),
                    .tag = std::move(tag),
                    .discard = item->data(DiscardRole).toBool(),
                });
            }
        }
    }

    void TaggerConfigTab::addEntry() {
        if (canRemove())
            m_entries.appendRow(makeEntry({.type = QStringLiteral("regex")}));
    }

    void TaggerConfigTab::removeEntry(int row) {
        m_entries.removeRow(row);
    }

    void TaggerConfigTab::setEntryType(int row, const QString &type) {
        m_entries.setData(m_entries.index(row, 0), type, TypeRole);
    }

    void TaggerConfigTab::setEntryTag(int row, const QString &tag) {
        m_entries.setData(m_entries.index(row, 0), tag, TagRole);
    }

    void TaggerConfigTab::setEntryValues(int row, const QString &values) {
        m_entries.setData(m_entries.index(row, 0), values, ValuesRole);
    }

    void TaggerConfigTab::setEntryDiscard(int row, bool discard) {
        m_entries.setData(m_entries.index(row, 0), discard, DiscardRole);
    }

    void TaggerConfigTab::applyConfig() {
        saveCurrentEntries();
        for (int row = 0; row < m_rules.rowCount(); ++row) {
            const auto &item = m_rules[row];
            if (item.builtin)
                continue;
            const auto &rule = item.customRule;
            if (rule.language.trimmed().isEmpty()) {
                selectRule(row);
                showWarning(tr("Error"),
                            tr("Custom rule #%L1 has an empty language.").arg(row + 1));
                return;
            }
            if (rule.entries.isEmpty()) {
                selectRule(row);
                showWarning(tr("Error"),
                            tr("Custom rule #%L1 has no complete entries.").arg(row + 1));
                return;
            }
            for (const auto &entry : rule.entries) {
                if (entry.type != QStringLiteral("regex"))
                    continue;
                for (const auto &value : entry.value) {
                    const auto validation = validateAutomationRegex(value);
                    if (!validation.valid) {
                        selectRule(row);
                        showWarning(tr("Invalid Regex"),
                                    tr("Rule \"%1\": regex error in \"%2\": %3")
                                        .arg(rule.language, value, validation.error));
                        return;
                    }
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
        settings.builtinTaggerEnabled.clear();
        settings.customTaggerRules.clear();

        QList<TaggerRuleIdentity> identities;
        identities.reserve(m_rules.rowCount());
        for (const auto &item : m_rules.items()) {
            identities.append({.language = item.name, .builtin = item.builtin});
            if (item.builtin) {
                settings.builtinTaggerEnabled[item.name] = item.enabled;
                continue;
            }
            const auto &rule = item.customRule;
            Automation::TaggerRuleDto converted{
                .ruleId = rule.ruleId,
                .name = rule.name,
                .language = rule.language,
                .enabled = item.enabled,
            };
            for (const auto &entry : rule.entries) {
                converted.entries.append({
                    .type = entry.type,
                    .value = entry.value,
                    .tag = entry.tag,
                    .discard = entry.discard,
                });
            }
            settings.customTaggerRules.append(std::move(converted));
        }
        settings.taggerOrder = TaggerRuleOrder::canonicalize({}, identities);
        const auto updated = runtime->settings().updateFillLyric({}, settings);
        if (!updated) {
            showWarning(tr("Error"), updated.getError().message);
            return;
        }
        emit configChanged();
    }
}
