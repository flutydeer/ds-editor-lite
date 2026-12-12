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
    const QString &text() const { return m_text; }
    void setInput(const QString &text, const QString &preedit, int cursor, int start, int end);

protected:
    void updatePolish() override;
    void geometryChange(const QRectF &next, const QRectF &previous) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    void refresh();

    QQuickItem *const m_field;
    QString m_text, m_preedit;
    int m_cursor = 0;
    int m_selectionStart = 0;
    int m_selectionEnd = 0;
    QFont m_font;
    QuickInlineTextEdit::Style m_style;
    QList<QInputMethodEvent::Attribute> m_composition;
    QTimer m_blink;
    bool m_cursorLit = true;
    int m_scroll = 0;
    QImage m_image;
    QRectF m_rect;
};
