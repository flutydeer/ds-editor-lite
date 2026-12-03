#ifndef SPLITTER_CONFIG_TAB_H
#define SPLITTER_CONFIG_TAB_H

#include "LyricRuleListModel.h"
#include "LyricRulePage.h"
#include "Model/AppOptions/Options/FillLyricOption.h"
#include "Modules/FillLyric/Utils/TextSplitter.h"

namespace FillLyric {
    class SplitterConfigTab final : public LyricRulePage {
        Q_OBJECT
        Q_PROPERTY(QAbstractItemModel *rules READ rules CONSTANT)
        Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRuleChanged)
        Q_PROPERTY(bool canRemove READ canRemove NOTIFY currentRuleChanged)
        Q_PROPERTY(QString ruleTitle READ ruleTitle NOTIFY currentRuleChanged)
        Q_PROPERTY(QString regexText READ regexText NOTIFY currentRuleChanged)

    public:
        explicit SplitterConfigTab(QWidget *parent = nullptr);

        void loadFromOption(const FillLyricOption *opt);
        QAbstractItemModel *rules();
        int currentRow() const;
        bool canRemove() const;
        QString ruleTitle() const;
        QString regexText() const;

        Q_INVOKABLE void selectRule(int row);
        Q_INVOKABLE void addRule();
        Q_INVOKABLE void removeRule();
        Q_INVOKABLE void moveRule(int from, int to);
        Q_INVOKABLE void setRuleEnabled(int row, bool enabled);
        Q_INVOKABLE void setRuleName(const QString &name);
        Q_INVOKABLE void setRulePatterns(const QString &patterns);
        Q_INVOKABLE void applyConfig();

    Q_SIGNALS:
        void currentRuleChanged();
        void configChanged();
        void jumpToTestRequested();

    private:
        struct RuleItem {
            QString name;
            bool builtin = false;
            bool enabled = true;
            QStringList builtinPatterns;
            CustomSplitterRule customRule;
        };

        LyricRuleListModel<RuleItem> m_rules;
        int m_currentRow = -1;
    };
} // namespace FillLyric

#endif // SPLITTER_CONFIG_TAB_H
