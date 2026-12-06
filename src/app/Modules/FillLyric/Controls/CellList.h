#pragma once

#include "Modules/FillLyric/Controls/LyricCell.h"
#include "Modules/FillLyric/Utils/G2pService.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"

namespace FillLyric {
    class LyricWrapView;

    class CellList final : public QObject {
        Q_OBJECT
    public:
        explicit CellList(const QList<LangNote> &notes, LyricWrapView *view);
        void layout(qreal top, qreal width);
        void measure(const QFont &font, const QFont &syllableFont);
        void editLyric(LyricCell *cell, const QString &text);
        void changeSyllable(LyricCell *cell, const QString &text);
        void clearCell(LyricCell *cell);
        void insertEmpty(qsizetype index);
        void selectCells(const QPointF &start, const QPointF &end);
        LyricCell *cellAt(const QPointF &position) const;
        QRectF handleRect() const;

        QRectF bounds() const {
            return m_bounds;
        }

        qreal y() const {
            return m_bounds.y();
        }

        void draw(QPainter &painter, const QRectF &visible, const CellQss &style, const QFont &font,
                  const QFont &syllableFont, const LyricCell *hovered, bool hoverHandle) const;

        QList<LyricCell *> m_cells;
        bool handleSelected = false;
        bool rowSelected = false;

    private:
        LyricWrapView *m_view;
        QRectF m_bounds;
    };
}
