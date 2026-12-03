#pragma once

#include "TrackListModel.h"
#include <QQuickWidget>

class QDrag;

class TrackListView final : public QQuickWidget {
    Q_OBJECT
public:
    explicit TrackListView(QWidget *parent = nullptr);
    ~TrackListView() override;
    QSize sizeHint() const override;
    TrackListModel *trackModel() const;
    int trackCount() const;
    TrackControlView *trackAt(int index) const;
    int currentRow() const;
    void setCurrentRow(int row);
    QRectF rowRect(int index) const;
    int rowAt(const QPointF &position) const;
    qreal scrollOffset() const;
    qreal maximumScrollOffset() const;
    void setScrollOffset(qreal offset);
    void setRowHeight(qreal height);
    bool moveTrackRow(int from, int to);
    void setQuickPresentationAttached(bool attached);
signals:
    void currentRowChanged(int row);
    void scrollOffsetChanged(qreal value);
    void wheelVerScale(QWheelEvent *event);
    void wheelVerScroll(QWheelEvent *event);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void startDrag(int row, const QPointF &pressPosition);
    bool routeWheel(QWheelEvent *event);
    bool openContextMenu(bool keyboard, const QPointF &position);
    void watchQuickPresentation(QQuickWindow *window);
    void updateStyle();
    QVariantMap colors() const;
    TrackListModel *m_model;
    QPointer<QDrag> m_nativeDrag;
    QPointer<QQuickWindow> m_presentationWindow;
    bool m_quickAttached = false;
    SingletonRegistry::Context m_context;
};
