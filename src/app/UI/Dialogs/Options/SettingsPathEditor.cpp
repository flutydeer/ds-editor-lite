#include "SettingsPathEditor.h"

#include <algorithm>
#include <utility>

void SettingsPathEditor::setPage(OptionPageModel *page) {
    if (m_page == page)
        return;
    m_page = page;
    emit pageChanged();
}

void SettingsPathEditor::setPaths(const QStringList &paths) {
    if (paths == m_paths)
        return;
    cancel();
    clearSelection();
    m_paths = paths;
    emit pathsChanged();
}

void SettingsPathEditor::setSelection(QList<int> rows, int anchor) {
    m_anchor = anchor;
    if (rows == m_selection)
        return;
    m_selection = std::move(rows);
    emit selectionChanged();
}

void SettingsPathEditor::select(int row, Qt::KeyboardModifiers modifiers) {
    if (row < 0 || row >= m_paths.size())
        return;
    if ((modifiers & Qt::ShiftModifier) && m_anchor >= 0) {
        QList<int> range;
        for (int i = std::min(row, m_anchor); i <= std::max(row, m_anchor); ++i)
            range.append(i);
        setSelection(std::move(range), m_anchor);
    } else if (modifiers & (Qt::ControlModifier | Qt::MetaModifier)) {
        auto rows = m_selection;
        if (!rows.removeOne(row))
            rows.insert(std::lower_bound(rows.begin(), rows.end(), row), row);
        setSelection(std::move(rows), row);
    } else {
        setSelection({row}, row);
    }
}

void SettingsPathEditor::clearSelection() {
    setSelection({}, -1);
}

void SettingsPathEditor::save(const QStringList &paths, QList<int> selection) {
    if (!m_page)
        return;
    const auto previous = m_paths;
    const auto selected = m_selection;
    const int previousAnchor = m_anchor;
    emit committing();
    if (!m_page->commit(m_key, paths)) {
        if (m_paths == previous)
            setSelection(selected, previousAnchor);
        return;
    }
    // The page can trim, canonicalize or deduplicate the submitted paths.
    selection.removeIf([this](int row) { return row >= m_paths.size(); });
    const int anchor = selection.value(0, -1);
    setSelection(std::move(selection), anchor);
}

void SettingsPathEditor::removeSelection() {
    if (m_selection.isEmpty())
        return;
    auto paths = m_paths;
    for (auto it = m_selection.crbegin(); it != m_selection.crend(); ++it)
        paths.removeAt(*it);
    save(paths);
}

void SettingsPathEditor::moveBy(int step) {
    if (m_selection.isEmpty() || (step != 1 && step != -1))
        return;
    auto paths = m_paths;
    auto rows = m_selection;
    // Move the leading row first, so contiguous rows stay together at the list edges.
    int previous = step < 0 ? -1 : int(paths.size());
    for (int i = 0; i < rows.size(); ++i) {
        auto &row = rows[step < 0 ? i : rows.size() - 1 - i];
        if (row + step != previous) {
            paths.swapItemsAt(row, row + step);
            row += step;
        }
        previous = row;
    }
    if (rows != m_selection)
        save(paths, std::move(rows));
}

void SettingsPathEditor::append(const QStringList &paths) {
    if (!paths.isEmpty())
        save(m_paths + paths);
}

void SettingsPathEditor::edit(int row) {
    if (row < 0 || row > m_paths.size() || m_dragRow >= 0 || m_editing == row)
        return;
    m_editing = row;
    emit sessionChanged();
}

void SettingsPathEditor::finishEdit(const QString &value) {
    const int row = m_editing;
    if (row < 0)
        return;
    cancel();
    auto paths = m_paths;
    if (value.isEmpty()) {
        if (row < paths.size()) {
            paths.removeAt(row);
            save(paths);
        }
        return;
    }
    if (row == paths.size())
        paths.append(value);
    else
        paths[row] = value;
    save(paths, {row});
}

void SettingsPathEditor::beginDrag(int row) {
    if (m_editing >= 0 || row < 0 || row >= m_paths.size())
        return;
    m_dragRow = row;
    emit sessionChanged();
    updateDrop(row);
}

void SettingsPathEditor::updateDrop(int row) {
    if (m_dragRow < 0 || row < 0 || row >= m_paths.size() || m_dropRow == row)
        return;
    m_dropRow = row;
    emit dropRowChanged();
}

void SettingsPathEditor::finishDrag() {
    const int row = m_dragRow;
    const int target = m_dropRow;
    if (row < 0)
        return;
    cancel();
    if (target < 0 || target == row)
        return;
    auto paths = m_paths;
    paths.move(row, target);
    save(paths, {target});
}

void SettingsPathEditor::cancel() {
    if (m_editing < 0 && m_dragRow < 0)
        return;
    m_editing = -1;
    m_dragRow = -1;
    m_dropRow = -1;
    emit sessionChanged();
    emit dropRowChanged();
}
