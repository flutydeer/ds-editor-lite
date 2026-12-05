#pragma once

#include "CellList.h"
#include <QPointer>
#include <lite/GUI/Controls/WheelInputController.h>
#include <QQuickItem>
#include <QVariantList>

class QQuickPaintedItem;

namespace FillLyric {
    class LyricWrapView : public QQuickItem {
        Q_OBJECT
        Q_PROPERTY(QStringList cellBackgroundBrush MEMBER m_cellBackgroundBrush)
        Q_PROPERTY(QStringList cellBorderPen MEMBER m_cellBorderPen)
        Q_PROPERTY(QStringList cellLyricPen MEMBER m_cellLyricPen)
        Q_PROPERTY(QStringList cellSyllablePen MEMBER m_cellSyllablePen)
        Q_PROPERTY(QStringList cellListSelectedFillBrush MEMBER m_cellListSelectedFillBrush)
        Q_PROPERTY(QStringList handleBackgroundBrush MEMBER m_handleBackgroundBrush)
        Q_PROPERTY(QStringList splitterPen MEMBER m_splitterPen)
        Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
        Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY metricsChanged)
        Q_PROPERTY(
            qreal scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollOffsetChanged)
    public:
        explicit LyricWrapView(const QString &qss, LyricLanguageContextPtr languageContext,
                               G2pService *g2pService, QQuickItem *parent = nullptr);
        ~LyricWrapView() override;
        void init(const QList<QList<LangNote>> &noteLists);

        const QList<CellList *> &cellLists() const {
            return m_rows;
        }

        G2pService *g2pService() const {
            return m_g2pService;
        }

        const LyricLanguageContextPtr &languageContext() const {
            return m_languageContext;
        }

        void setStyleSheetContent(const QString &qss);
        QVariantMap colors() const;
        void measureRow(CellList *row);
        QFont syllableFont() const;
        QFont font() const { return m_font; }
        void setFont(const QFont &font);

        qreal contentHeight() const {
            return m_contentHeight;
        }

        qreal scrollOffset() const {
            return m_scrollOffset;
        }

        void setScrollOffset(qreal value);
        void ensureVisible(const LyricCell *cell);
        QPointF mapContentToView(QPointF pos) const;
        QRectF viewportRect() const;
        QList<LyricCell *> selectedCells() const;
        QList<CellList *> selectedRows() const;
        void paintViewport(QPainter &painter) const;
        Q_INVOKABLE void setRasterOffset(QPointF offset);

        Q_INVOKABLE void press(QPointF pos, int button, int modifiers);
        Q_INVOKABLE void movePointer(QPointF pos, int buttons, int modifiers);
        Q_INVOKABLE void release(QPointF pos, int button, int modifiers);
        Q_INVOKABLE void clearHover();
        void wheel(QWheelEvent *event);
        Q_INVOKABLE bool keyPressed(int key, int modifiers);
        Q_INVOKABLE QPointF menuPosition() const;
        Q_INVOKABLE QVariantList menuAt(QPointF pos);
        Q_INVOKABLE void editAt(QPointF pos);
        Q_INVOKABLE void commitEdit(const QString &text);
        Q_INVOKABLE void cancelEdit();
    signals:
        void fontSizeChanged();
        void noteCountChanged(int count);
        void metricsChanged();
        void scrollOffsetChanged();
        void colorsChanged();
        void editRequested(QRectF rect, const QString &text);
        void syllableRequested(const QString &title, const QString &label);
        void foldLeftRequested();
        void insertTextRequested();

    protected:
        QQuickItem *previewForm() const { return m_form; }

    private:
        void layoutRows();
        void updateAppearance();
        void clearSelection(bool keepCells = false);
        void selectRange(QPointF start, QPointF end);
        void removeCells(const QList<LyricCell *> &cells);
        void moveRows(const QList<CellList *> &rows, bool up);
        void removeRows(const QList<CellList *> &rows);
        void addRow(qsizetype index);
        void splitRow(LyricCell *cell);
        CellList *rowAt(QPointF pos) const;
        static QString cellText(const char *text);

        QStringList m_cellBackgroundBrush, m_cellBorderPen, m_cellLyricPen, m_cellSyllablePen;
        QStringList m_cellListSelectedFillBrush, m_handleBackgroundBrush, m_splitterPen;
        CellQss m_style;
        QFont m_font;
        QQuickItem *m_form = nullptr;
        QQuickItem *m_viewport = nullptr;
        QQuickPaintedItem *m_canvas = nullptr;
        QList<CellList *> m_rows;
        QPointer<LyricCell> m_hoverCell, m_editCell;
        QPointer<CellList> m_hoverRow;
        QObject *m_actions = nullptr;
        bool m_editingSyllable = false;
        QPointF m_press, m_anchor, m_cursor;
        QPointF m_rasterOffset;
        qreal m_scrollOffset = 0, m_contentHeight = 0;
        int m_noteCount = -1;
        WheelInputController m_scrollInput;
        LyricLanguageContextPtr m_languageContext;
        G2pService *m_g2pService;
    };
}
