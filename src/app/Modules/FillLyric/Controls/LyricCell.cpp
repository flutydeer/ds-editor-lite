#include "LyricCell.h"
#include "CellList.h"
#include <lite/GUI/Utils/ScreenTextImage.h>
#include <QFontMetrics>
#include <QPainter>

namespace FillLyric {
    namespace {
        constexpr qreal padding = 3;
        constexpr qreal borderSpace = 2.5;
        constexpr qreal wordPadding = 3;
        constexpr qreal gap = 5;
        constexpr qreal textInset = 5;
    }

    LyricCell::LyricCell(const LangNote &note, CellList *row) : QObject(row), m_note(note) {
    }

    CellList *LyricCell::row() const {
        return static_cast<CellList *>(parent());
    }

    void LyricCell::measure(const QFont &font, const QFont &syllableFont) {
        const auto textSize = [](const QFont &face, const QString &value) {
            const QFontMetrics metrics(face);
            const auto size = metrics.boundingRect(value).size();
            return size.height() > 0 ? size : metrics.boundingRect(QStringLiteral("0")).size();
        };
        m_lyricSize = textSize(font, m_note.lyric);
        m_syllableSize = textSize(syllableFont, m_note.syllable);
    }

    QRectF LyricCell::bounds() const {
        return {position, QSizeF(std::max(m_lyricSize.width(), m_syllableSize.width()) +
                                     2 * (textInset + padding + borderSpace + wordPadding),
                                 padding + m_syllableSize.height() + gap + m_lyricSize.height() +
                                     2 * (borderSpace + wordPadding))};
    }

    QRectF LyricCell::lyricRect() const {
        return {position.x() + padding, position.y() + padding + m_syllableSize.height() + gap,
                bounds().width() - 2 * padding, m_lyricSize.height() + 2 * wordPadding};
    }

    QRectF LyricCell::syllableRect() const {
        const qreal width = m_syllableSize.width() + 2 * textInset;
        return {bounds().center().x() - width / 2, position.y() + padding, width,
                qreal(m_syllableSize.height())};
    }

    bool LyricCell::contains(const QPointF &point) const {
        return lyricRect().contains(point) || syllableRect().contains(point);
    }

    void LyricCell::draw(QPainter &painter, const QFont &font, const QFont &syllableFont,
                         const CellQss &style, bool hovered) const {
        const int state = selected ? 2 : hovered ? 1 : 0;
        const int pronunciation = m_note.revised ? 2 : m_note.candidates.size() > 1 ? 1 : 0;
        auto face = syllableFont;
        if (pronunciation != 0)
            face.setWeight(QFont::Bold);
        painter.setFont(face);
        painter.setPen(style.cellSyllablePen.at(pronunciation));
        const auto phonetic = syllableRect().translated(textInset, 0).adjusted(0, 0, 0, 0.5);
        ScreenTextImage::drawText(painter, phonetic, Qt::AlignLeft | Qt::AlignTop,
                                  m_note.revised ? m_note.syllableRevised : m_note.syllable, false,
                                  style.surface);

        const auto word = lyricRect();
        painter.setPen(style.cellBorderPen.at(state));
        painter.setBrush(style.cellBackgroundBrush.at(state));
        painter.drawRoundedRect(word, padding / 2, padding / 2);
        painter.setFont(font);
        painter.setPen(style.cellLyricPen.at(pronunciation));
        const qreal textWidth = m_lyricSize.width() + 2 * textInset;
        ScreenTextImage::drawText(painter,
                                  QRectF(word.center().x() - textWidth / 2 + textInset,
                                         word.top() + wordPadding, textWidth,
                                         m_lyricSize.height() + 0.5),
                                  Qt::AlignLeft | Qt::AlignTop, m_note.lyric, false, style.surface);
    }
}
