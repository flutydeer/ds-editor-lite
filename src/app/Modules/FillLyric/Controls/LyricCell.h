#pragma once

#include "Modules/FillLyric/LangCommon.h"
#include <QBrush>
#include <QFont>
#include <QObject>
#include <QPen>
#include <QRectF>

class QPainter;

namespace FillLyric {
    class CellList;

    struct CellQss {
        QVector<QBrush> cellBackgroundBrush{Qt::NoBrush, QColor(255, 255, 255, 15),
                                            QColor(255, 255, 255, 30)};
        QVector<QPen> cellBorderPen{QPen(QColor(83, 83, 85), 2), QPen(QColor(137, 137, 139), 2),
                                    QPen(QColor(155, 186, 255), 2)};
        QVector<QPen> cellLyricPen{QColor(240, 240, 240), QColor(240, 240, 240),
                                   QColor(240, 240, 240), QColor(240, 240, 240)};
        QVector<QPen> cellSyllablePen{QColor(240, 240, 240), QColor(155, 186, 255),
                                      QColor(255, 204, 153), QColor(255, 155, 157)};
        QBrush selectedLine;
        QColor surface;
        QVector<QBrush> handleBrush{QColor(83, 83, 85), QColor(137, 137, 139),
                                    QColor(112, 156, 255)};
        QPen splitter{QColor(120, 120, 120), 0.5};
    };

    class LyricCell final : public QObject {
        Q_OBJECT
    public:
        explicit LyricCell(const LangNote &note, CellList *row);

        LangNote *note() {
            return &m_note;
        }

        const LangNote *note() const {
            return &m_note;
        }

        QString lyric() const {
            return m_note.lyric;
        }

        QString syllable() const {
            return m_note.syllable;
        }

        CellList *row() const;
        QRectF bounds() const;
        QRectF lyricRect() const;
        QRectF syllableRect() const;

        bool isSelected() const {
            return selected;
        }

        bool contains(const QPointF &point) const;
        void measure(const QFont &font, const QFont &syllableFont);
        void draw(QPainter &painter, const QFont &font, const QFont &syllableFont,
                  const CellQss &style, bool hovered) const;

        QPointF position;
        bool selected = false;

    private:
        LangNote m_note;
        QSize m_lyricSize;
        QSize m_syllableSize;
    };
}
