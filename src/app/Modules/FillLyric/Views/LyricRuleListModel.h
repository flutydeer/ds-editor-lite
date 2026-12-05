#pragma once

#include <QAbstractListModel>
#include <QList>

#include <utility>

namespace FillLyric {
    template <typename Rule>
    class LyricRuleListModel final : public QAbstractListModel {
        enum Role { BuiltinRole = Qt::UserRole + 1, EnabledRole };

    public:
        int rowCount(const QModelIndex &parent = {}) const override {
            return parent.isValid() ? 0 : static_cast<int>(m_rules.size());
        }

        QVariant data(const QModelIndex &index, int role) const override {
            if (!index.isValid() || !contains(index.row()))
                return {};
            const auto &rule = m_rules.at(index.row());
            switch (role) {
                case Qt::DisplayRole:
                    return rule.name;
                case BuiltinRole:
                    return rule.builtin;
                case EnabledRole:
                    return rule.enabled;
                default:
                    return {};
            }
        }

        QHash<int, QByteArray> roleNames() const override {
            return {{Qt::DisplayRole, "ruleName"},
                    {BuiltinRole, "builtinRule"},
                    {EnabledRole, "enabledRule"}};
        }

        bool contains(int row) const {
            return row >= 0 && row < rowCount();
        }

        const QList<Rule> &items() const {
            return m_rules;
        }

        Rule &operator[](int row) {
            return m_rules[row];
        }

        const Rule &operator[](int row) const {
            return m_rules.at(row);
        }

        void reset(QList<Rule> rules) {
            beginResetModel();
            m_rules = std::move(rules);
            endResetModel();
        }

        int append(Rule rule) {
            const int row = rowCount();
            beginInsertRows({}, row, row);
            m_rules.append(std::move(rule));
            endInsertRows();
            return row;
        }

        void remove(int row) {
            beginRemoveRows({}, row, row);
            m_rules.removeAt(row);
            endRemoveRows();
        }

        bool move(int from, int to) {
            if (!contains(from) || !contains(to) || from == to)
                return false;
            beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
            m_rules.move(from, to);
            endMoveRows();
            return true;
        }

        void setEnabled(int row, bool enabled) {
            if (!contains(row) || m_rules.at(row).enabled == enabled)
                return;
            m_rules[row].enabled = enabled;
            emit dataChanged(index(row), index(row), {EnabledRole});
        }

        void setName(int row, const QString &name) {
            if (m_rules.at(row).name == name)
                return;
            m_rules[row].name = name;
            emit dataChanged(index(row), index(row), {Qt::DisplayRole});
        }

    private:
        QList<Rule> m_rules;
    };
}
