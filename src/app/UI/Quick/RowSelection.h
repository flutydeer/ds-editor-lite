#pragma once

#include <QList>
#include <Qt>
#include <algorithm>
#include <numeric>

namespace RowSelection {
    inline QList<int> range(int first, int last) {
        QList<int> rows(std::max(0, last - first + 1));
        std::iota(rows.begin(), rows.end(), first);
        return rows;
    }

    // Keep rows sorted so a block can move or be removed in display order.
    inline QList<int> select(QList<int> rows, int &anchor, int row, Qt::KeyboardModifiers modifiers,
                             bool checkbox = false) {
        const bool additive = modifiers & (Qt::ControlModifier | Qt::MetaModifier);
        if ((modifiers & Qt::ShiftModifier) && anchor >= 0) {
            const int first = std::min(row, anchor);
            const int last = std::max(row, anchor);
            auto selected = range(first, last);
            if (additive) {
                rows.removeIf([=](int index) { return index >= first && index <= last; });
                selected += rows;
                std::sort(selected.begin(), selected.end());
            }
            return selected;
        }
        anchor = row;
        if (!additive && !checkbox)
            return {row};
        if (!rows.removeOne(row))
            rows.insert(std::lower_bound(rows.begin(), rows.end(), row), row);
        return rows;
    }
}
