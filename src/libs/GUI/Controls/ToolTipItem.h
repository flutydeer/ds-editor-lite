#ifndef TOOLTIPITEM_H
#define TOOLTIPITEM_H

#include <QFont>
#include <QImage>
#include <QQuickItem>
#include <QStringList>

// Rich text is laid out at the window's device scale during GUI-thread polish.
// The scene graph retains the card texture while the popup moves or fades.
class ToolTipItem final : public QQuickItem {
    Q_OBJECT
public:
    explicit ToolTipItem(QQuickItem *parent = nullptr);

    QString title() const;
    void setTitle(const QString &title);
    QString shortcutKey() const;
    void setShortcutKey(const QString &shortcut);
    QStringList message() const;
    void setMessage(const QStringList &lines);
    void setTextFont(const QFont &font);
    void setLayoutDirection(Qt::LayoutDirection direction);
    void setLayoutSpacing(int horizontal, int vertical);
    QRect cardRect() const;

signals:
    void contentSizeChanged(QSize size);

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void geometryChange(const QRectF &geometry, const QRectF &oldGeometry) override;

private:
    struct TextBlock {
        QString text;
        QFont font;
        QColor color;
        QRect rect;
        bool rich = false;
    };

    void refreshTheme();
    void layoutContent();
    void updateShadow(qreal dpr);
    void requestContent();

    QString m_title;
    QString m_shortcut;
    QStringList m_messages;
    QFont m_font;
    QColor m_background, m_border, m_titleColor, m_shortcutColor, m_messageColor, m_shadowColor;
    Qt::LayoutDirection m_direction = Qt::LeftToRight;
    int m_horizontalSpacing = 6;
    int m_verticalSpacing = 6;
    QList<TextBlock> m_blocks;
    QImage m_shadow;
    QImage m_cardImage;
};

#endif // TOOLTIPITEM_H
