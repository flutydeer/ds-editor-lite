#include "AdaptiveToolBarLayout.h"

#include <algorithm>

namespace AdaptiveToolBarLayout {

    Plan calculate(const QList<Entry> &entries, int width, const QMap<int, QSize> &moreSizes,
                   int itemSpacing, int groupSpacing) {
        QList<int> display;
        for (int i = 0; i < entries.size(); ++i) {
            if (entries[i].applicable)
                display.append(i);
        }
        std::stable_sort(display.begin(), display.end(), [&](int a, int b) {
            if (entries[a].group != entries[b].group)
                return entries[a].group < entries[b].group;
            return entries[a].order < entries[b].order;
        });
        QMap<int, QList<int>> groups;
        for (const int index : display)
            groups[entries[index].group].append(index);
        const auto place = [&](const QList<int> &kept) {
            Plan result;
            result.inlineItems = kept;
            result.itemRects.resize(entries.size());
            int x = 0;
            int height = 0;
            for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
                if (it != groups.cbegin())
                    x += groupSpacing;
                const int start = x;
                int groupHeight = 0;
                bool hasInline = false;
                bool hasOverflow = false;
                for (const int index : it.value()) {
                    if (!kept.contains(index)) {
                        result.overflowItems.append(index);
                        hasOverflow = true;
                        continue;
                    }
                    if (hasInline)
                        x += itemSpacing;
                    result.itemRects[index] = QRect(QPoint(x, 0), entries[index].size);
                    x += entries[index].size.width();
                    groupHeight = qMax(groupHeight, entries[index].size.height());
                    hasInline = true;
                }
                if (hasOverflow) {
                    if (hasInline)
                        x += itemSpacing;
                    const auto size = moreSizes.value(it.key());
                    result.moreRects.insert(it.key(), QRect(QPoint(x, 0), size));
                    x += size.width();
                    groupHeight = qMax(groupHeight, size.height());
                }
                result.groupRects.insert(it.key(), QRect(start, 0, x - start, groupHeight));
                height = qMax(height, groupHeight);
            }
            result.fullSize = QSize(x, height);
            return result;
        };
        auto result = place(display);
        const auto fullSize = result.fullSize;
        if (fullSize.width() > width) {
            auto removal = display;
            std::stable_sort(removal.begin(), removal.end(), [&](int a, int b) {
                if (entries[a].priority != entries[b].priority)
                    return entries[a].priority < entries[b].priority;
                return display.indexOf(a) > display.indexOf(b);
            });
            auto kept = display;
            for (const int index : removal) {
                kept.removeOne(index);
                result = place(kept);
                if (result.fullSize.width() <= width)
                    break;
            }
        }
        result.fullSize = fullSize;
        return result;
    }

    Plan calculate(const QList<Entry> &entries, int width, const QSize &moreSize, int itemSpacing,
                   int groupSpacing) {
        QMap<int, QSize> moreSizes;
        for (const auto &entry : entries)
            moreSizes.insert(entry.group, moreSize);
        return calculate(entries, width, moreSizes, itemSpacing, groupSpacing);
    }

}
