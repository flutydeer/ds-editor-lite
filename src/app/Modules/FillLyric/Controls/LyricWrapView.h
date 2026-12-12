#pragma once

#include "CellList.h"
#include "UI/Utils/QuickMenuActions.h"
#include <QPointer>
#include <lite/GUI/Controls/WheelInputController.h>
#include <QQuickItem>
#include <QVariantList>

class QQuickPaintedItem;

namespace FillLyric {
    class LyricWrapView : public QQuickItem {
        Q_OBJECT
        Q_PROPERTY(QFont gridFont READ font NOTIFY fontSizeChanged)
        Q_PROPERTY(QString foldText MEMBER m_foldText NOTIFY foldTextChanged)
        Q_PROPERTY(QString countText MEMBER m_countText NOTIFY countTextChanged)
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
        void measureRow(CellList *row);
        QFont syllableFont() const;
        QFont font() const { return m_font; }
        void setFoldLeftText(const QString &text);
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
        Q_INVOKABLE void attachGrid(QQuickItem *viewport, QQuickItem *pixels, qreal rowWidth,
                                    QPointF offset);
        Q_INVOKABLE void setRowWidth(qreal width);
        Q_INVOKABLE void setRasterOffset(QPointF offset);

        Q_INVOKABLE void press(QPointF pos, int button, int modifiers);
        Q_INVOKABLE void movePointer(QPointF pos, int buttons, int modifiers);
        Q_INVOKABLE void release(QPointF pos, int button, int modifiers);
        Q_INVOKABLE void clearHover();
        void wheel(QWheelEvent *event);
        Q_INVOKABLE bool keyPressed(int key, int modifiers);
        Q_INVOKABLE QPointF menuPosition() const;
        Q_INVOKABLE QList<QuickMenuEntry> menuAt(QPointF pos);
        Q_INVOKABLE void editAt(QPointF pos);
        Q_INVOKABLE void commitEdit(const QString &text);
        Q_INVOKABLE void cancelEdit();
    signals:
        void foldTextChanged();
        void countTextChanged();
        void fontSizeChanged();
        void noteCountChanged(int count);
        void metricsChanged();
        void scrollOffsetChanged();
        void editRequested(QRectF rect, const QString &text);
        void syllableRequested(const QString &title, const QString &label);
        void foldLeftRequested();
        void insertTextRequested();

    protected:
        void setCountText(const QString &text);


    private:
        void layoutRows();
        void clearSelection(bool keepCells = false);
        void selectRange(QPointF start, QPointF end);
        void removeCells(const QList<LyricCell *> &cells);
        void moveRows(const QList<CellList *> &rows, bool up);
        void removeRows(const QList<CellList *> &rows);
        void addRow(qsizetype index);
        void splitRow(LyricCell *cell);
        CellList *rowAt(QPointF pos) const;
        static QString cellText(const char *text);

        QString m_foldText;
        QString m_countText;
        qreal m_rowWidth = 0;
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
