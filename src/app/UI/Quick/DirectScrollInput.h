#pragma once

#include "UI/Views/Common/ElasticScroll.h"
#include "UI/Views/Common/EditorPanGlide.h"

#include <QPointer>
#include <QQuickItem>

// Adapts precision wheel events to a Flickable. The Flickable still owns
// touch dragging, delegate grabs, native flicks and keyboard navigation.
class DirectScrollInput : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QPointF position READ scrollPosition WRITE setScrollPosition NOTIFY metricsChanged)
    Q_PROPERTY(QPointF maximum MEMBER m_maximum NOTIFY metricsChanged)
    Q_PROPERTY(bool horizontalOnly MEMBER m_horizontalOnly)
    Q_PROPERTY(bool scrolling READ scrolling NOTIFY scrollingChanged)
public:
    explicit DirectScrollInput(QQuickItem *parent = nullptr);

    QPointF scrollPosition() const {
        return m_position;
    }
    [[nodiscard]] bool scrolling() const;

    void setScrollPosition(QPointF position);
    Q_INVOKABLE void bind(QQuickItem *viewport, bool handleWheel);
    Q_INVOKABLE void panBy(QPointF delta, Qt::ScrollPhase phase);
    Q_INVOKABLE void reset();

signals:
    void metricsChanged();
    void panStarted();
    void positionRequested(QPointF offset);
    void scrollingChanged();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void releaseWheel();
    Qt::Orientations applyPan(QPointF delta, Qt::ScrollPhase phase);
    void updateScrolling();

    QPointer<QQuickItem> m_viewport;
    QPointer<QQuickWindow> m_wheelWindow;
    QPointer<const QPointingDevice> m_wheelDevice;
    QPointF m_position;
    QPointF m_maximum;
    bool m_horizontalOnly = false;
    bool m_applying = false;
    bool m_pointerPanning = false;
    bool m_scrolling = false;
    ElasticScroll m_pan;
    EditorPanGlide m_glide;
};
