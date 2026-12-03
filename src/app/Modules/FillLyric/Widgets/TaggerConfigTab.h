#pragma once

#include "LyricRuleListModel.h"
#include "LyricRulePage.h"
#include "Model/AppOptions/Options/FillLyricOption.h"
#include "Modules/FillLyric/Utils/TextTagger.h"

#include <QStandardItemModel>

namespace FillLyric {
    class TaggerConfigTab final : public LyricRulePage {
        Q_OBJECT
        Q_PROPERTY(QAbstractItemModel *rules READ rules CONSTANT)
        Q_PROPERTY(QAbstractItemModel *entries READ entries CONSTANT)
        Q_PROPERTY(QStringList knownLanguages READ knownLanguages CONSTANT)
        Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRuleChanged)
        Q_PROPERTY(bool canRemove READ canRemove NOTIFY currentRuleChanged)
        Q_PROPERTY(QString ruleLanguage READ ruleLanguage NOTIFY currentRuleChanged)
        Q_PROPERTY(QString builtinEntries READ builtinEntries NOTIFY currentRuleChanged)

    public:
        explicit TaggerConfigTab(QWidget *parent = nullptr);

        void loadFromOption(const FillLyricOption *opt);
        QAbstractItemModel *rules();
        QAbstractItemModel *entries();
        QStringList knownLanguages() const;
        int currentRow() const;
        bool canRemove() const;
        QString ruleLanguage() const;
        QString builtinEntries() const;

        Q_INVOKABLE void selectRule(int row);
        Q_INVOKABLE void addRule();
        Q_INVOKABLE void removeRule();
        Q_INVOKABLE void moveRule(int from, int to);
        Q_INVOKABLE void setRuleEnabled(int row, bool enabled);
        Q_INVOKABLE void setRuleLanguage(const QString &language);
        Q_INVOKABLE void addEntry();
        Q_INVOKABLE void removeEntry(int row);
        Q_INVOKABLE void setEntryType(int row, const QString &type);
        Q_INVOKABLE void setEntryTag(int row, const QString &tag);
        Q_INVOKABLE void setEntryValues(int row, const QString &values);
        Q_INVOKABLE void setEntryDiscard(int row, bool discard);
        Q_INVOKABLE void applyConfig();

    Q_SIGNALS:
        void currentRuleChanged();
        void configChanged();
        void jumpToTestRequested();

    private:
        enum EntryRole { TypeRole = Qt::UserRole + 1, TagRole, ValuesRole, DiscardRole };
        struct RuleItem {
            QString name;
            bool builtin = false;
            bool enabled = true;
            TaggerRuleInfo builtinInfo;
            CustomTaggerRule customRule;
        };

        QStandardItem *makeEntry(const CustomTaggerEntry &entry) const;
        void loadCurrentEntries();
        void saveCurrentEntries();

        LyricRuleListModel<RuleItem> m_rules;
        QStandardItemModel m_entries;
        const QStringList m_knownLanguages;
        int m_currentRow = -1;
    };
}
