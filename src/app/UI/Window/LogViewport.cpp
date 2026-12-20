#include "LogViewport.h"

#include "LogWindow.h"
#include <QGuiApplication>
#include <QStyleHints>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

LogViewport::LogViewport(int rowExtent, QObject *parent) : QObject(parent), m_extent(rowExtent) {
}

qreal LogViewport::travel() const {
    return std::max(0., m_rows * m_extent - m_height);
}

qreal LogViewport::pageFraction() const {
    const auto page = std::max(1., std::floor(m_height / m_extent));
    return std::min(1., page / std::max(1, m_rows));
}

qreal LogViewport::columnWidth(int column, qreal width, const QList<qreal> &overrides) const {
    constexpr std::array<qreal, LogWindowModel::TextColumn> defaults{100, 48, 180};
    if (overrides.value(column, -1) >= 0)
        return overrides.at(column);
    if (column >= 0 && column < LogWindowModel::TextColumn)
        return defaults[column];
    for (int i = 0; i < LogWindowModel::TextColumn; ++i)
        width -= overrides.value(i, -1) >= 0 ? overrides.at(i) : defaults[i];
    return std::max(32., width);
}

void LogViewport::setFollowing(bool follow) {
    if (m_following == follow)
        return;
    m_following = follow;
    emit followingChanged();
    if (follow)
        requestRestore();
}

void LogViewport::requestRestore(bool resizeColumns) {
    m_resizeColumns |= resizeColumns;
    if (m_pending)
        return;
    // A filter can publish multiple disjoint removals before TableView has its final cells.
    m_pending = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_pending = false;
            emit restoreRequested(std::exchange(m_resizeColumns, false));
        },
        Qt::QueuedConnection);
}

void LogViewport::resize(int rows, qreal height) {
    if (m_rows == rows && m_height == height)
        return;
    m_rows = rows;
    m_height = height;
    emit rangeChanged();
    requestRestore();
}

void LogViewport::layoutReady(int topRow) {
    if (topRow >= 0 && (m_waitingForCells || travel() == 0))
        requestRestore();
}

void LogViewport::restore(int topRow, qreal offset) {
    m_waitingForCells = m_rows > 0 && topRow < 0;
    if (m_rows <= 0 || m_waitingForCells)
        return;
    if (!travel())
        emit alignFirstRow();
    else if (m_following || offset > travel())
        emit alignLastRow();
}

void LogViewport::seek(qreal offset) {
    if (m_rows <= 0 || !travel())
        return;
    setFollowing(offset >= travel());
    const qreal position = std::clamp(offset, 0., travel());
    const int row = std::min(m_rows - 1, int(position / m_extent));
    emit alignRow(row, position - row * m_extent);
}

void LogViewport::reveal(int row, qreal offset) {
    if (row < 0 || row >= m_rows)
        return;
    const auto top = row * m_extent;
    const auto bottom = top + m_extent;
    if (top < offset)
        seek(top);
    else if (bottom > offset + m_height)
        seek(bottom - m_height);
    else
        setFollowing(offset >= travel());
}

void LogViewport::wheel(QPointF pixels, QPointF angles, Qt::KeyboardModifiers modifiers,
                        qreal offset) {
    const auto unit = m_extent * QGuiApplication::styleHints()->wheelScrollLines() / 120.;
    const auto delta = pixels.isNull() ? angles * unit : pixels;
    const bool shifted = modifiers.testFlag(Qt::ShiftModifier);
    if (delta.x() || (shifted && delta.y()))
        emit scrollHorizontally(delta.x() ? -delta.x() : -delta.y());
    if (!shifted && delta.y())
        seek(offset - delta.y());
}
