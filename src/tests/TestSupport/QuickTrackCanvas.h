#pragma once

#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TracksRhiWidget.h"
#include "UI/Views/Common/EditorCanvasDiagnostics.h"
#include "Model/AppStatus/AppStatus.h"
#include "QuickItems.h"
#include <lite/Support/ObjectContext.h>
#include <QCoreApplication>
#include <QKeyEvent>
#include <QtTest/QTest>

namespace TestSupport {
    class TrackCanvasWindow final : public QQuickWindow {
    public:
        TrackCanvasWindow() : m_canvas(new TrackCanvasItem(contentItem())) {
            ObjectContext::bind(this);
            bindEditorCanvasDiagnostics(*m_canvas, QStringLiteral("TracksRhi"));
            const auto resizeCanvas = [this] { m_canvas->setSize(contentItem()->size()); };
            connect(contentItem(), &QQuickItem::widthChanged, m_canvas, resizeCanvas);
            connect(contentItem(), &QQuickItem::heightChanged, m_canvas, resizeCanvas);
            resizeCanvas();
        }

        [[nodiscard]] TrackCanvasItem &canvas() const { return *m_canvas; }

    private:
        TrackCanvasItem *const m_canvas;
    };

    class TrackEditorWindow final : public QQuickWindow {
    public:
        TrackEditorWindow() : m_editor(this) {
            ObjectContext::bind(this);
            m_editor.attachQuickPresentation(contentItem());
        }

        [[nodiscard]] TrackEditorView &editor() { return m_editor; }
        [[nodiscard]] const TrackEditorView &editor() const { return m_editor; }

    private:
        TrackEditorView m_editor;
    };

    inline TrackCanvasItem *trackItem(TracksRhiWidget *host) {
        return qobject_cast<TrackCanvasItem *>(host->rootObject());
    }

    inline TrackCanvasItem *trackItem(TrackCanvasItem *item) { return item; }

    template<class Canvas>
    QPoint trackScenePoint(Canvas *host, const QPointF &scenePoint) {
        return (scenePoint - trackItem(host)->scrollOffset()).toPoint();
    }

    template<class Canvas>
    qreal trackSceneX(Canvas *host, double tick) {
        return trackItem(host)->scrollOffset().x() +
               (tick - host->startTick()) * trackItem(host)->width() /
                   (host->endTick() - host->startTick());
    }

    template<class Canvas>
    void setTrackStart(Canvas *host, double tick) {
        auto *item = trackItem(host);
        item->setScrollOffset({trackSceneX(host, tick), item->scrollOffset().y()});
    }

    template<class Canvas>
    void setTrackHorizontalOffset(Canvas *host, double x) {
        auto *item = trackItem(host);
        item->setScrollOffset({x, item->scrollOffset().y()});
    }

    template<class Canvas>
    void cancelTrackGesture(Canvas *host) {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        if (auto *input = trackItem(host)->window())
            QCoreApplication::sendEvent(input, &escape);
    }

    // Re-read visible geometry after every edit; the clip can move between
    // tracks, disappear on undo, or be recreated with the same model id.
    struct TrackClipReference {
        TrackCanvasItem *host;
        int id;
        TrackCanvasItem::ClipPresentation presentation() const {
            if (const auto shown = trackItem(host)->clipPresentation(id))
                return *shown;
            QTest::qFail("The clip is outside the presented track viewport", __FILE__, __LINE__);
            return {};
        }
        QRectF bounds() const { return presentation().viewportRect; }
        QRectF sceneBounds() const { return bounds().translated(trackItem(host)->scrollOffset()); }
        QRectF titleBounds() const { return presentation().titleViewportRect; }
        int start() const { return presentation().contentStartTick; }
        int length() const { return presentation().contentLength; }
        int clipStart() const {
            const auto shown = presentation();
            return shown.visibleStartTick - shown.contentStartTick;
        }
        int clipLen() const {
            const auto shown = presentation();
            return shown.visibleEndTick - shown.visibleStartTick;
        }
        int trackIndex() const { return presentation().trackIndex; }
        bool isSelected() const { return presentation().selected; }
        bool activeClip() const { return presentation().active; }
        bool isTitleEditing() const { return presentation().titleEditing; }
    };

    inline std::optional<TrackClipReference> trackClip(const TrackEditorView &editor, int id) {
        auto *host = editor.canvas();
        if (!host || !appModel->findClipById(id))
            return std::nullopt;
        return TrackClipReference{host, id};
    }

    inline std::optional<TrackClipReference> trackClip(const TrackEditorWindow &window, int id) {
        return trackClip(window.editor(), id);
    }

    template<class Canvas>
    QQuickItem *trackTitleField(Canvas *host) {
        return trackItem(host)->template findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    }

    inline void trackMouseClick(QQuickItem *item, Qt::MouseButton button,
                                Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mouseClick(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void trackMouseDClick(QQuickItem *item, Qt::MouseButton button,
                                 Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mouseDClick(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void trackMousePress(QQuickItem *item, Qt::MouseButton button,
                                Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mousePress(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void trackMouseRelease(QQuickItem *item, Qt::MouseButton button,
                                  Qt::KeyboardModifiers modifiers, QPointF point) {
        QTest::mouseRelease(item->window(), button, modifiers, item->mapToScene(point).toPoint());
    }

    inline void trackMouseMove(QQuickItem *item, QPointF point) {
        QTest::mouseMove(item->window(), item->mapToScene(point).toPoint());
    }

    inline void typeTrackText(QQuickItem &item, QStringView text) {
        for (const auto character : text)
            QTest::keyClick(item.window(), character.toLatin1());
    }

    class TrackTouchSequence final {
    public:
        TrackTouchSequence(QQuickItem &item, QPointingDevice *device)
            : m_item(item), m_sequence(QTest::touchEvent(item.window(), device, false)) {}

        TrackTouchSequence &press(int id, QPointF point) {
            m_sequence.press(id, m_item.mapToScene(point).toPoint());
            return *this;
        }

        TrackTouchSequence &move(int id, QPointF point) {
            m_sequence.move(id, m_item.mapToScene(point).toPoint());
            return *this;
        }

        TrackTouchSequence &release(int id, QPointF point) {
            m_sequence.release(id, m_item.mapToScene(point).toPoint());
            return *this;
        }

        TrackTouchSequence &stationary(int id) {
            m_sequence.stationary(id);
            return *this;
        }

        bool commit(bool processEvents = true) { return m_sequence.commit(processEvents); }

    private:
        QQuickItem &m_item;
        QTest::QTouchEventSequence m_sequence;
    };
}
