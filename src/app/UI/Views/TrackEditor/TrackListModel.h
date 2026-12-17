#pragma once

#include "TrackControlView.h"
#include "UI/Views/Common/EdgeAutoScroller.h"
#include <QAbstractListModel>
#include <QSizeF>
#include <memory>

class QQuickItem;
class QuickInlineTextEdit;
namespace WindowDialogs {
    class DialogExecution;
}

class TrackListModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int trackCount READ trackCount NOTIFY countChanged)
    Q_PROPERTY(int currentRow READ currentRow WRITE setCurrentRow NOTIFY currentRowChanged)
    Q_PROPERTY(qreal rowHeight READ rowHeight WRITE setRowHeight NOTIFY rowHeightChanged)
    Q_PROPERTY(
        qreal scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollOffsetChanged)
    Q_PROPERTY(qreal dropBoundaryY READ dropBoundaryY NOTIFY dragChanged)
    Q_PROPERTY(int dragRow READ dragRow NOTIFY dragChanged)
public:
    explicit TrackListModel(QObject *parent = nullptr);
    ~TrackListModel() override;
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int trackCount() const;
    Q_INVOKABLE TrackControlView *trackAt(int index) const;
    int indexOf(const TrackControlView *row) const;
    void insert(int index, TrackControlView *row);
    void remove(int index);
    bool move(int from, int to);
    int currentRow() const;
    void setCurrentRow(int row);
    qreal rowHeight() const;
    void setRowHeight(qreal height);
    qreal scrollOffset() const;
    qreal maximumScrollOffset() const;
    void setScrollOffset(qreal value);
    bool syncScrollOffset(qreal value);
    Q_INVOKABLE void setViewportSize(const QSizeF &size);
    Q_INVOKABLE QRectF rowRect(int index) const;
    Q_INVOKABLE int rowAt(QPointF position) const;
    int dragRow() const;
    qreal dropBoundaryY() const;
    Q_INVOKABLE void editName(int index, QQuickItem *viewport, QQuickItem *label);
    Q_INVOKABLE void finishEditing();
    Q_INVOKABLE void cancelEditing();
    Q_INVOKABLE void beginReorder(int index, QPointF position);
    Q_INVOKABLE void moveReorder(QPointF position);
    void leaveDropArea();
    Q_INVOKABLE void endReorder(QPointF position);
    Q_INVOKABLE void cancelReorder();
signals:
    void countChanged();
    void currentRowChanged(int row);
    void rowHeightChanged();
    void scrollOffsetChanged(qreal offset);
    void scrollRequested(qreal offset);
    void dragChanged();

private:
    int insertionAt(QPointF position) const;
    void updateDropBoundary(QPointF position);
    QList<TrackControlView *> m_rows;
    SingletonRegistry::Context m_context;
    int m_currentRow = -1;
    qreal m_rowHeight = 72;
    qreal m_scrollOffset = 0;
    QSizeF m_viewport;
    EdgeAutoScroller m_edgeScroll;
    QPointer<TrackControlView> m_dragTarget;
    std::unique_ptr<WindowDialogs::DialogExecution> m_reorderExecution;
    QPointF m_pointer;
    int m_dropIndex = -1;
    QPointer<TrackControlView> m_editedTrack;
    QPointer<QuickInlineTextEdit> m_editor;
};
