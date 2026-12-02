#ifndef OVERLAYSCROLLBAR_H
#define OVERLAYSCROLLBAR_H

#include <lite/GUI/Controls/OverlayScrollBarVisual.h>

#include <QPointer>
#include <QScrollBar>

class QAbstractScrollArea;
class QContextMenuEvent;

class OverlayScrollBar : public QScrollBar, public OverlayScrollBarVisual {
    Q_OBJECT
    Q_PROPERTY(QColor handleColor READ handleColor WRITE setHandleColor)

public:
    explicit OverlayScrollBar(Qt::Orientation orientation, QWidget *parent = nullptr);
    ~OverlayScrollBar() override;

    void attachTo(QAbstractScrollArea *scrollArea);
    void attachToViewport(QWidget *viewport);
    void updatePosition();
    /** Whether the bar may auto-show/hide based on range (default true). When set to
     * false it is force-hidden and later rangeChanged will not show it again. */
    void setRangeVisible(bool visible);
    /// Makes the two bars aware of each other so that, when both are shown, their
    /// tails recede at the bottom-right corner instead of overlapping.
    void setCompanion(OverlayScrollBar *companion);

    /// Reparents the bar onto a different geometry host (e.g. a popup container
    /// or a padded panel) while keeping the scroll area as the data source. The
    /// bar pins to the host's trailing edge, so a viewport inset within the host
    /// does not drag the bar over the content it scrolls.
    void setGeometryHost(QWidget *host);

    static OverlayScrollBar *install(QAbstractScrollArea *scrollArea,
                                     Qt::Orientation orientation = Qt::Horizontal);
    static OverlayScrollBar *installOn(QWidget *viewport,
                                       Qt::Orientation orientation = Qt::Horizontal);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void updateLayout();
    [[nodiscard]] bool willShow() const;
    void setViewport(QWidget *viewport);
    int pixelPosToRangeValue(int pos) const;

    // QPointer: the viewport may be destroyed before this bar (sibling widgets
    // of the same scroll area), while application-level events can still arrive
    // during that destruction window.
    QPointer<QWidget> m_viewport;
    bool m_rangeVisible = true;
    bool m_applicationFilterInstalled = false;
    OverlayScrollBar *m_companion = nullptr;
    QWidget *m_geometryHost = nullptr;
};

#endif // OVERLAYSCROLLBAR_H
