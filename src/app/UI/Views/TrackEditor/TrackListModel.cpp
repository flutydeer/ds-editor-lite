#include "TrackListModel.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/Common/EditorScrollUtils.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <QGuiApplication>
#include <QQuickItem>

#include <algorithm>
#include <cmath>

TrackListModel::TrackListModel(QObject *parent)
    : QAbstractListModel(parent), m_context(SingletonRegistry::current()),
      m_rowHeight(TracksEditorGlobal::trackHeight),
      m_reorder(*this, RowReorder::DropArea::RowsAndTrailingSpace) {
    connect(&m_reorder, &RowReorder::scrollRequested, this, &TrackListModel::setScrollOffset);
    connect(&m_reorder, &RowReorder::moveRequested, this, &TrackListModel::commitReorder);
    connect(&m_reorder, &RowReorder::sourceChanged, this, [this] {
        const SingletonRegistry::Scope scope(m_context);
        if (dragRow() < 0) {
            m_reorderExecution.reset();
            return;
        }
        m_reorderExecution = std::make_unique<WindowDialogs::DialogExecution>(this);
        setCurrentRow(dragRow());
    });
}

TrackListModel::~TrackListModel() = default;

int TrackListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : trackCount();
}

QVariant TrackListModel::data(const QModelIndex &index, int role) const {
    auto *row = trackAt(index.row());
    if (!row || !index.isValid())
        return {};
    if (role == Qt::UserRole)
        return QVariant::fromValue(row);
    if (role == Qt::DisplayRole)
        return row->name();
    return {};
}

QHash<int, QByteArray> TrackListModel::roleNames() const {
    return {
        {Qt::UserRole, "track"}
    };
}

int TrackListModel::trackCount() const {
    return static_cast<int>(m_rows.size());
}

TrackControlView *TrackListModel::trackAt(int index) const {
    return m_rows.value(index);
}

int TrackListModel::indexOf(const TrackControlView *row) const {
    return m_rows.indexOf(row);
}

void TrackListModel::insert(int index, TrackControlView *row) {
    if (!row || index < 0 || index > trackCount())
        return;
    beginInsertRows({}, index, index);
    m_rows.insert(index, row);
    endInsertRows();
    connect(row, &TrackControlView::presentationChanged, this, [this, row] {
        const auto position = indexOf(row);
        if (position >= 0) {
            const auto at = this->index(position);
            emit dataChanged(at, at, {Qt::DisplayRole});
        }
    });
    emit countChanged();
}

void TrackListModel::remove(int index) {
    if (index < 0 || index >= trackCount())
        return;
    auto *row = m_rows.at(index);
    row->cancelColorPreview();
    if (row == m_editedTrack)
        cancelEditing();
    beginRemoveRows({}, index, index);
    m_rows.removeAt(index);
    endRemoveRows();
    row->deleteLater();
    syncScrollOffset(m_scrollOffset);
    emit countChanged();
}

bool TrackListModel::move(int from, int to) {
    if (from == to)
        return true;
    if (from < 0 || from >= trackCount() || to < 0 || to >= trackCount())
        return false;
    if (!beginMoveRows({}, from, from, {}, to > from ? to + 1 : to))
        return false;
    m_rows.move(from, to);
    endMoveRows();
    return true;
}

int TrackListModel::currentRow() const {
    return m_currentRow;
}

void TrackListModel::setCurrentRow(int row) {
    const int selected = row >= 0 && row < trackCount() ? row : -1;
    if (selected != m_currentRow) {
        m_currentRow = selected;
        emit currentRowChanged(selected);
    }
}

qreal TrackListModel::rowHeight() const {
    return m_rowHeight;
}

void TrackListModel::setRowHeight(qreal height) {
    if (!std::isfinite(height) || height <= 0 || qFuzzyCompare(m_rowHeight, height))
        return;
    finishEditing();
    cancelReorder();
    m_rowHeight = height;
    // The view needs the new delegate heights before it can map the clamped offset.
    emit rowHeightChanged();
    syncScrollOffset(m_scrollOffset);
}

qreal TrackListModel::scrollOffset() const {
    return m_scrollOffset;
}

qreal TrackListModel::maximumScrollOffset() const {
    return EditorScrollUtils::rangeMaximum((trackCount() + 1) * m_rowHeight, m_viewport.height());
}

void TrackListModel::setScrollOffset(qreal value) {
    if (syncScrollOffset(value))
        emit scrollRequested(m_scrollOffset);
}

// Clamping a shrinking range during zoom must not send a new scroll gesture to the canvas.
bool TrackListModel::syncScrollOffset(qreal value) {
    return presentScrollOffset(std::clamp(value, 0., maximumScrollOffset()));
}

void TrackListModel::followListPan(qreal value) {
    if (presentScrollOffset(value))
        emit listPanned(value);
}

bool TrackListModel::presentScrollOffset(qreal offset) {
    if (!std::isfinite(offset) || qFuzzyCompare(m_scrollOffset + 1., offset + 1.))
        return false;
    finishEditing();
    m_scrollOffset = offset;
    emit scrollOffsetChanged(offset);
    return true;
}

void TrackListModel::setViewportSize(const QSizeF &size) {
    m_viewport = size;
    syncScrollOffset(m_scrollOffset);
}

QRectF TrackListModel::rowRect(int index) const {
    if (index < 0 || index > trackCount())
        return {};
    const auto layout = rowLayout();
    return {0, layout.top(index) - m_scrollOffset, m_viewport.width(), qreal(layout.height(index))};
}

int TrackListModel::rowAt(QPointF position) const {
    const int row = rowLayout().rowAt(position.y() + m_scrollOffset);
    return row <= trackCount() ? row : -1;
}

void TrackListModel::revealRow(int index) {
    if (!trackAt(index))
        return;
    setCurrentRow(index);
    const auto rect = rowRect(index);
    if (rect.top() < 0)
        setScrollOffset(m_scrollOffset + rect.top());
    else if (rect.bottom() > m_viewport.height())
        setScrollOffset(m_scrollOffset + rect.bottom() - m_viewport.height());
}

void TrackListModel::editName(int index, QQuickItem *viewport, QQuickItem *label) {
    const SingletonRegistry::Scope scope(m_context);
    auto *row = trackAt(index);
    if (!row || !viewport || !label)
        return;
    finishEditing();
    if (!m_editor) {
        m_editor = new QuickInlineTextEdit(viewport);
        connect(m_editor, &QuickInlineTextEdit::textSubmitted, this, [this](const QString &text) {
            const auto track = m_editedTrack;
            m_editedTrack.clear();
            if (track)
                track->rename(text);
        });
        connect(m_editor, &QuickInlineTextEdit::editCancelled, this,
                [this] { m_editedTrack.clear(); });
    }
    m_editedTrack = row;
    QuickInlineTextEdit::Style style;
    style.horizontalPadding = 8;
    style.radius = 4;
    style.fullBorder = true;
    style.accessibleName = tr("Track name");
    const auto rect = label->mapRectToItem(viewport, label->boundingRect()).toAlignedRect();
    const auto font = QGuiApplication::font();
    if (!m_editor->showAt(rect, row->name(), font, style))
        m_editedTrack.clear();
}

void TrackListModel::finishEditing() {
    if (m_editor && m_editor->isEditing())
        m_editor->submit();
}

void TrackListModel::cancelEditing() {
    if (m_editor && m_editor->isEditing())
        m_editor->cancel();
    m_editedTrack.clear();
}

void TrackListModel::commitReorder(int from, int to) {
    const SingletonRegistry::Scope scope(m_context);
    const QPointer<TrackControlView> row = trackAt(from);
    if (!row)
        return;
    TrackController::onMoveTrack(from, to);
    if (row)
        setCurrentRow(indexOf(row));
}
