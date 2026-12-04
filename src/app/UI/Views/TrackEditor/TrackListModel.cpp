#include "TrackListModel.h"

#include <lite/GUI/Utils/WindowDialogs.h>
#include "Controller/TrackController.h"
#include "Global/TracksEditorGlobal.h"
#include "UI/Views/Common/QuickInlineTextEdit.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QQuickItem>

#include <QApplication>
#include <algorithm>
#include <cmath>

TrackListModel::TrackListModel(QObject *parent)
    : QAbstractListModel(parent), m_context(SingletonRegistry::current()),
      m_rowHeight(TracksEditorGlobal::trackHeight) {
    connect(&m_edgeScroll, &EdgeAutoScroller::frame, this, [this](double dt) {
        if (!m_dragTarget)
            return;
        const auto step = m_edgeScroll.computeDragStep(m_pointer, QRectF({}, m_viewport), dt);
        setScrollOffset(m_scrollOffset + step.y());
        updateDropBoundary(m_pointer);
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
    cancelReorder();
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
    cancelReorder();
    auto *row = m_rows.at(index);
    row->cancelColorPreview();
    if (row == m_editedTrack)
        cancelEditing();
    beginRemoveRows({}, index, index);
    m_rows.removeAt(index);
    endRemoveRows();
    row->deleteLater();
    setScrollOffset(m_scrollOffset);
    emit countChanged();
}

bool TrackListModel::move(int from, int to) {
    if (from == to)
        return true;
    if (from < 0 || from >= trackCount() || to < 0 || to >= trackCount())
        return false;
    cancelReorder();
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
    m_rowHeight = height;
    setScrollOffset(m_scrollOffset);
    emit rowHeightChanged();
}

qreal TrackListModel::scrollOffset() const {
    return m_scrollOffset;
}

qreal TrackListModel::maximumScrollOffset() const {
    return std::max(0., qRound(m_rows.size() * m_rowHeight) + qRound(m_rowHeight) -
                            m_viewport.height());
}

void TrackListModel::setScrollOffset(qreal value) {
    if (!std::isfinite(value))
        return;
    const auto offset = std::clamp(value, 0., maximumScrollOffset());
    if (!qFuzzyCompare(m_scrollOffset + 1., offset + 1.)) {
        finishEditing();
        m_scrollOffset = offset;
        emit scrollOffsetChanged(offset);
    }
}

void TrackListModel::setViewportSize(const QSizeF &size) {
    m_viewport = size;
    setScrollOffset(m_scrollOffset);
}

QRectF TrackListModel::rowRect(int index) const {
    if (index < 0 || index > trackCount())
        return {};
    const auto top = qRound(index * m_rowHeight);
    const auto height =
        index < trackCount() ? qRound((index + 1) * m_rowHeight) - top : qRound(m_rowHeight);
    return {0, top - m_scrollOffset, m_viewport.width(), double(height)};
}

int TrackListModel::rowAt(QPointF position) const {
    const auto y = position.y() + m_scrollOffset;
    const auto row = static_cast<int>(std::floor(y / m_rowHeight));
    for (int i = std::max(0, row - 1); i <= std::min(trackCount(), row + 1); ++i)
        if (position.y() >= rowRect(i).top() && position.y() < rowRect(i).bottom())
            return i;
    return -1;
}

int TrackListModel::dragRow() const {
    return m_dragTarget ? indexOf(m_dragTarget) : -1;
}

qreal TrackListModel::dropIndicatorY() const {
    return m_dropIndex < 0 ? -1
                           : std::clamp(rowRect(m_dropIndex).top() - 1., 0.,
                                        std::max(0., m_viewport.height() - 2.));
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
    const auto *theme = ThemeManager::instance();
    QuickInlineTextEdit::Style style{
        theme->semanticColor(QStringLiteral("control.foreground.default")),
        theme->semanticColor(QStringLiteral("surface.input")),
        theme->semanticColor(QStringLiteral("control.border.focus")),
        theme->semanticColor(QStringLiteral("selection.textFill")),
        theme->semanticColor(QStringLiteral("selection.text"))};
    style.horizontalPadding = 8;
    style.radius = 4;
    style.fullBorder = true;
    style.outline = theme->semanticColor(QStringLiteral("control.border.default"));
    style.accessibleName = tr("Track name");
    const auto rect = label->mapRectToItem(viewport, label->boundingRect()).toAlignedRect();
    const auto font = viewport->property("controlFont").value<QFont>();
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

void TrackListModel::beginReorder(int index, QPointF position) {
    cancelReorder();
    m_dragTarget = trackAt(index);
    if (!m_dragTarget)
        return;
    const SingletonRegistry::Scope scope(m_context);
    m_reorderExecution = std::make_unique<WindowDialogs::DialogExecution>(this);
    setCurrentRow(index);
    m_edgeScroll.prepareDrag(position, Qt::Vertical);
    m_pointer = position;
    emit dragChanged();
}

int TrackListModel::insertionAt(QPointF position) const {
    if (!m_dragTarget || m_rows.isEmpty() || !QRectF({}, m_viewport).contains(position))
        return -1;
    const int row = rowAt(position);
    if (row < 0)
        return position.y() >= rowRect(trackCount() - 1).center().y() ? trackCount() : -1;
    if (row == trackCount() || position.y() < rowRect(row).center().y())
        return row;
    return row + 1;
}

void TrackListModel::updateDropBoundary(QPointF position) {
    int at = insertionAt(position);
    const int from = dragRow();
    if (at == from || at == from + 1)
        at = -1;
    if (m_dropIndex != at || m_dropIndex >= 0) {
        m_dropIndex = at;
        emit dragChanged();
    }
}

void TrackListModel::moveReorder(QPointF position) {
    if (!m_dragTarget)
        return;
    m_pointer = position;
    const QRectF target({}, m_viewport);
    if (!target.contains(position)) {
        leaveDropArea();
        return;
    }
    if (!m_edgeScroll.isDragArmed())
        m_edgeScroll.prepareDrag(position, Qt::Vertical);
    m_edgeScroll.updateDragState(position, target, QApplication::startDragDistance());
    updateDropBoundary(position);
}

void TrackListModel::leaveDropArea() {
    m_edgeScroll.stopDrag();
    if (m_dropIndex >= 0) {
        m_dropIndex = -1;
        emit dragChanged();
    }
}

void TrackListModel::endReorder(QPointF position) {
    const SingletonRegistry::Scope scope(m_context);
    const int from = dragRow();
    const int to = insertionAt(position);
    auto row = m_dragTarget;
    cancelReorder();
    if (!row || from < 0 || to < 0 || to == from || to == from + 1)
        return;
    TrackController::onMoveTrack(from, to);
    if (row)
        setCurrentRow(indexOf(row));
}

void TrackListModel::cancelReorder() {
    m_edgeScroll.stopDrag();
    m_reorderExecution.reset();
    if (m_dragTarget || m_dropIndex >= 0) {
        m_dragTarget.clear();
        m_dropIndex = -1;
        emit dragChanged();
    }
}
