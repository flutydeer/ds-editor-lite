#pragma once

#include "TrackListModel.h"
#include <QPointer>
#include <QSize>

class QQuickItem;
class QQuickWindow;
class QWheelEvent;

class TrackListView final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QList<QColor> trackColors READ trackColors NOTIFY paletteChanged)
public:
    explicit TrackListView(QObject *parent = nullptr);
    ~TrackListView() override;
    [[nodiscard]] QSize sizeHint() const;
    [[nodiscard]] QQuickItem *rootObject() const { return m_root; }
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
    Q_INVOKABLE void setTrackMenuVisible(bool visible) { m_trackMenuVisible = visible; }
    Q_INVOKABLE void restoreSingerFocus(QQuickItem *opener);
signals:
    void menuRequested(TrackControlView *track, QPointF position);
    void paletteChanged();
    void currentRowChanged(int row);
    void scrollOffsetChanged(qreal value);
    void wheelVerScale(QWheelEvent *event);
    void wheelVerScroll(QWheelEvent *event);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool routeWheel(QWheelEvent *event);
    bool openContextMenu(bool keyboard, const QPointF &position);
    void watchQuickPresentation(QQuickWindow *window);
    QList<QColor> trackColors() const;
    void retranslate();
    TrackListModel *m_model;
    QQuickItem *m_root = nullptr;
    bool m_trackMenuVisible = false;
    QPointer<QQuickWindow> m_presentationWindow;
    SingletonRegistry::Context m_context;
};
