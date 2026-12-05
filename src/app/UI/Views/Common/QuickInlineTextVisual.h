#pragma once

#include "QuickInlineTextEdit.h"
#include <QImage>
#include <QInputMethodEvent>
#include <QQuickItem>
#include <QTimer>

// The text field owns input, selection, the clipboard and the IME. This item
// rasterizes its current line on the display's pixel grid during GUI polish.
class QuickInlineTextVisual final : public QQuickItem {
    Q_OBJECT
public:
    QuickInlineTextVisual(QQuickItem *host, QQuickItem *field);
    void configure(const QFont &font, const QuickInlineTextEdit::Style &style);
    void setComposition(const QInputMethodEvent &event);
public slots:
    void refresh();
protected:
    void updatePolish() override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    QQuickItem *const m_field;
    QFont m_font;
    QuickInlineTextEdit::Style m_style;
    QList<QInputMethodEvent::Attribute> m_composition;
    QTimer m_blink;
    bool m_cursorLit = true;
    int m_scroll = 0;
    QImage m_image;
    QRectF m_rect;
};
