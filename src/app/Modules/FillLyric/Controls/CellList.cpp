#include "CellList.h"
#include "LyricWrapView.h"
#include <QPainter>

namespace FillLyric {
    namespace {
        constexpr qreal lineMargin = 5;
        constexpr qreal handleWidth = 13;
        constexpr qreal handleMargin = 4;
    }

    CellList::CellList(const QList<LangNote> &notes, LyricWrapView *view)
        : QObject(view), m_view(view) {
        m_cells.reserve(notes.size());
        for (const auto &note : notes)
            m_cells.append(new LyricCell(note, this));
    }

    void CellList::measure(const QFont &font, const QFont &syllableFont) {
        for (auto *cell : m_cells)
            cell->measure(font, syllableFont);
    }

    void CellList::layout(qreal top, qreal width) {
        const qreal start = handleWidth + 3;
        qreal x = start;
        qreal y = top + (top > 0 ? lineMargin + 2 : lineMargin / 2);
        for (auto *cell : m_cells) {
            const auto size = cell->bounds().size();
            if (x + size.width() > width) {
                x = start;
                y += size.height();
            }
            cell->position = {x, y};
            x += size.width();
        }
        m_bounds = {0, top, width,
                    y - top + lineMargin +
                        (m_cells.isEmpty() ? 0 : m_cells.last()->bounds().height())};
    }

    QRectF CellList::handleRect() const {
        return {handleMargin, y() + lineMargin + handleMargin, handleWidth - 2 * handleMargin,
                m_bounds.height() - 2 * handleMargin};
    }

    void CellList::draw(QPainter &painter, const QRectF &visible, const CellQss &style,
                        const QFont &font, const QFont &syllableFont, const LyricCell *hovered,
                        bool hoverHandle) const {
        if (rowSelected)
            painter.fillRect(m_bounds.translated(0, y() > 0 ? lineMargin + 2 : lineMargin / 2),
                             style.selectedLine);
        if (y() > 0)
            painter.fillRect(QRectF(lineMargin, y() + lineMargin, m_bounds.width() - lineMargin, 1),
                             style.splitter.color());
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.handleBrush.at(handleSelected ? 2 : hoverHandle ? 1 : 0));
        painter.drawRoundedRect(handleRect().adjusted(0, handleMargin / 2, 0, -handleMargin / 2),
                                handleMargin / 2, handleMargin / 2);
        const auto first = std::lower_bound(
            m_cells.cbegin(), m_cells.cend(), visible.top(),
            [](const LyricCell *cell, qreal top) { return cell->bounds().bottom() < top; });
        for (auto it = first; it != m_cells.cend() && (*it)->position.y() <= visible.bottom();
             ++it) {
            const auto *cell = *it;
            cell->draw(painter, font, syllableFont, style, cell == hovered);
        }
    }

    LyricCell *CellList::cellAt(const QPointF &position) const {
        const auto first = std::lower_bound(
            m_cells.cbegin(), m_cells.cend(), position.y(),
            [](const LyricCell *cell, qreal y) { return cell->bounds().bottom() < y; });
        for (auto it = first; it != m_cells.cend() && (*it)->position.y() <= position.y(); ++it)
            if ((*it)->contains(position))
                return *it;
        return nullptr;
    }

    void CellList::selectCells(const QPointF &start, const QPointF &end) {
        for (auto *cell : m_cells) {
            const auto rect = cell->bounds();
            const bool afterStart =
                start.y() < rect.top() || (start.y() < rect.bottom() && start.x() < rect.right());
            const bool beforeEnd =
                end.y() > rect.bottom() || (end.y() >= rect.top() && rect.left() < end.x());
            cell->selected = afterStart && beforeEnd;
        }
    }

    void CellList::editLyric(LyricCell *cell, const QString &text) {
        if (cell->lyric() == text)
            return;
        QList<LangNote> notes;
        notes.reserve(m_cells.size());
        for (const auto *entry : m_cells)
            notes.append(*entry->note());
        notes[m_cells.indexOf(cell)].lyric = text;
        if (m_view->g2pService() && m_view->languageContext()) {
            const auto results = m_view->g2pService()->convert(notes, *m_view->languageContext());
            for (qsizetype index = 0; index < results.size(); ++index) {
                auto *note = m_cells[index]->note();
                const auto &result = results.at(index);
                note->lyric = notes.at(index).lyric;
                note->language = result.language;
                note->g2pId = result.g2pId;
                note->syllable = result.pronunciation;
                note->candidates = result.candidates;
            }
        } else {
            cell->note()->lyric = text;
        }
        m_view->measureRow(this);
    }

    void CellList::changeSyllable(LyricCell *cell, const QString &text) {
        cell->note()->syllableRevised = text;
        cell->note()->revised = true;
        m_view->measureRow(this);
    }

    void CellList::insertEmpty(qsizetype index) {
        auto *cell = new LyricCell({}, this);
        m_cells.insert(index, cell);
        m_view->measureRow(this);
    }

    void CellList::clearCell(LyricCell *cell) {
        *cell->note() = LangNote();
        cell->measure(m_view->font(), m_view->syllableFont());
    }
}
