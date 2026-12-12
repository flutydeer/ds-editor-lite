#pragma once

#include <QFont>
#include <lite/Tasking/TaskGlobal.h>
#include <QImage>
#include <QQuickPaintedItem>

void registerScreenControls();

class ScreenControlStyle final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY controlFontChanged)
    Q_PROPERTY(QFont windowSymbolFont READ windowSymbolFont CONSTANT)
    Q_PROPERTY(int disabledTextMargin READ disabledTextMargin NOTIFY disabledTextMarginChanged)
public:
    explicit ScreenControlStyle(QObject *parent = nullptr);
    QFont controlFont() const;
    QFont windowSymbolFont() const;
    Q_INVOKABLE QString windowIcon(const QString &name, const QColor &tint, qreal dpr) const;
    int disabledTextMargin() const;

signals:
    void controlFontChanged();
    void disabledTextMarginChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
};

// Screen-aligned text using the application's control font metrics.
class ScreenLabelRaster : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString text MEMBER m_text NOTIFY labelChanged)
    Q_PROPERTY(QFont labelFont MEMBER m_font NOTIFY labelChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY appearanceChanged)
    Q_PROPERTY(QColor surface MEMBER m_surface NOTIFY appearanceChanged)
    Q_PROPERTY(Qt::Alignment horizontalAlignment MEMBER m_alignment NOTIFY appearanceChanged)
    Q_PROPERTY(Qt::Alignment verticalAlignment MEMBER m_verticalAlignment NOTIFY appearanceChanged)
    Q_PROPERTY(Qt::TextElideMode elide MEMBER m_elide NOTIFY appearanceChanged)
    Q_PROPERTY(bool wrap MEMBER m_wrap NOTIFY labelChanged)
    Q_PROPERTY(int mnemonicFlags MEMBER m_mnemonicFlags NOTIFY labelChanged)
    Q_PROPERTY(int platformMnemonicFlags READ platformMnemonicFlags CONSTANT)
    Q_PROPERTY(bool clipGlyphs MEMBER m_clipGlyphs NOTIFY appearanceChanged)
    Q_PROPERTY(bool layeredBackground MEMBER m_layeredBackground NOTIFY appearanceChanged)
    Q_PROPERTY(int glyphMargin READ glyphMargin CONSTANT)
    Q_PROPERTY(QPointF pixelOffset MEMBER m_pixelOffset NOTIFY appearanceChanged)

public:
    explicit ScreenLabelRaster(QQuickItem *parent = nullptr);
    void setLabel(const QString &text, const QFont &font, const QColor &ink,
                  Qt::Alignment horizontalAlignment);
    // An LCD glyph can cover a pixel outside its logical advance.
    static constexpr int glyphMargin() { return 2; }
    int platformMnemonicFlags() const;

signals:
    void labelChanged();
    void appearanceChanged();

private:
    void updateMetrics();
    void geometryChange(const QRectF &geometry, const QRectF &oldGeometry) override;
    void paint(QPainter *painter) override;
    QString m_text;
    QFont m_font;
    QColor m_color;
    QColor m_surface;
    QPointF m_pixelOffset;
    Qt::Alignment m_alignment = Qt::AlignLeft;
    Qt::Alignment m_verticalAlignment = Qt::AlignVCenter;
    Qt::TextElideMode m_elide = Qt::ElideRight;
    bool m_wrap = false;
    int m_mnemonicFlags = 0;
    bool m_clipGlyphs = false;
    bool m_layeredBackground = false;
};

class ScreenShapeRaster : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QColor fill MEMBER m_fill NOTIFY appearanceChanged)
    Q_PROPERTY(QColor underlay MEMBER m_underlay NOTIFY appearanceChanged)
    Q_PROPERTY(QColor stroke MEMBER m_stroke NOTIFY appearanceChanged)
    Q_PROPERTY(QColor bottomStroke MEMBER m_bottomStroke NOTIFY appearanceChanged)
    Q_PROPERTY(QImage backdrop MEMBER m_backdrop NOTIFY appearanceChanged)
    Q_PROPERTY(bool hasBackdrop READ hasBackdrop NOTIFY appearanceChanged)
    Q_PROPERTY(qreal radius MEMBER m_radius NOTIFY appearanceChanged)
    Q_PROPERTY(qreal rightRadius MEMBER m_rightRadius NOTIFY appearanceChanged)
    Q_PROPERTY(Qt::Edges squareEdges MEMBER m_squareEdges NOTIFY appearanceChanged)
    Q_PROPERTY(Qt::Edges strokeEdges MEMBER m_strokeEdges NOTIFY appearanceChanged)
    Q_PROPERTY(qreal inset MEMBER m_inset NOTIFY appearanceChanged)
    Q_PROPERTY(bool circle MEMBER m_circle NOTIFY appearanceChanged)
    Q_PROPERTY(QPointF pixelOffset MEMBER m_pixelOffset NOTIFY appearanceChanged)
public:
    explicit ScreenShapeRaster(QQuickItem *parent = nullptr);

    bool hasBackdrop() const {
        return !m_backdrop.isNull();
    }

signals:
    void appearanceChanged();

private:
    void paint(QPainter *painter) override;
    QColor m_fill;
    QColor m_underlay;
    QColor m_stroke = Qt::transparent;
    QColor m_bottomStroke;
    QImage m_backdrop;
    qreal m_radius = 0;
    qreal m_rightRadius = -1;
    Qt::Edges m_squareEdges;
    Qt::Edges m_strokeEdges = Qt::LeftEdge | Qt::RightEdge | Qt::TopEdge | Qt::BottomEdge;
    qreal m_inset = 0;
    bool m_circle = false;
    QPointF m_pixelOffset;
};

class ScreenProgressRaster : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QColor track MEMBER m_track NOTIFY appearanceChanged)
    Q_PROPERTY(QColor total MEMBER m_total NOTIFY appearanceChanged)
    Q_PROPERTY(QColor secondary MEMBER m_secondary NOTIFY appearanceChanged)
    Q_PROPERTY(QColor currentTask MEMBER m_currentTask NOTIFY appearanceChanged)
    Q_PROPERTY(double progress MEMBER m_progress NOTIFY appearanceChanged)
    Q_PROPERTY(double indeterminateTime MEMBER m_indeterminateTime NOTIFY appearanceChanged)
    Q_PROPERTY(QPointF pixelOffset MEMBER m_pixelOffset NOTIFY appearanceChanged)
public:
    enum Status { Normal = TaskGlobal::Normal, Warning = TaskGlobal::Warning, Error = TaskGlobal::Error };
    Q_ENUM(Status)

    explicit ScreenProgressRaster(QQuickItem *parent = nullptr);
signals:
    void appearanceChanged();
private:
    void paint(QPainter *painter) override;
    QColor m_track, m_total, m_secondary, m_currentTask;
    double m_progress = 0;
    double m_indeterminateTime = -1;
    QPointF m_pixelOffset;
};
