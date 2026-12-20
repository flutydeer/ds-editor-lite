#pragma once

#include <QObject>
#include <QPointF>

class LogViewport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int rowExtent READ rowExtent CONSTANT)
    Q_PROPERTY(qreal travel READ travel NOTIFY rangeChanged)
    Q_PROPERTY(qreal pageFraction READ pageFraction NOTIFY rangeChanged)
    Q_PROPERTY(bool following READ following WRITE setFollowing NOTIFY followingChanged)

public:
    explicit LogViewport(int rowExtent, QObject *parent);

    int rowExtent() const {
        return m_extent;
    }

    qreal travel() const;
    qreal pageFraction() const;

    bool following() const {
        return m_following;
    }

    void setFollowing(bool follow);
    Q_INVOKABLE void requestRestore(bool resizeColumns = false);

    Q_INVOKABLE void resize(int rows, qreal height);
    Q_INVOKABLE void layoutReady(int topRow);
    Q_INVOKABLE void restore(int topRow, qreal offset);
    Q_INVOKABLE void wheel(QPointF pixels, QPointF angles, Qt::KeyboardModifiers modifiers,
                           qreal offset);
    Q_INVOKABLE void seek(qreal offset);
    Q_INVOKABLE void reveal(int row, qreal offset);
    Q_INVOKABLE qreal columnWidth(int column, qreal width, const QList<qreal> &overrides) const;

signals:
    void rangeChanged();
    void followingChanged();
    void restoreRequested(bool resizeColumns);
    void alignFirstRow();
    void alignLastRow();
    void alignRow(int row, qreal inset);
    void scrollHorizontally(qreal delta);

private:
    const int m_extent;
    int m_rows = 0;
    qreal m_height = 0;
    bool m_following = true;
    bool m_pending = false;
    bool m_waitingForCells = false;
    bool m_resizeColumns = false;
};
