#pragma once

#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/TrackEditor/TracksRhiWidget.h"
#include "Model/AppStatus/AppStatus.h"
#include "QuickItems.h"
#include <QCoreApplication>
#include <QKeyEvent>
#include <QtTest/QTest>

namespace TestSupport {
    inline TrackCanvasItem *trackItem(TracksRhiWidget *host) {
        return qobject_cast<TrackCanvasItem *>(host->rootObject());
    }

    inline QPoint trackScenePoint(TracksRhiWidget *host, const QPointF &scenePoint) {
        return (scenePoint - trackItem(host)->scrollOffset()).toPoint();
    }

    inline qreal trackSceneX(TracksRhiWidget *host, double tick) {
        return trackItem(host)->scrollOffset().x() +
               (tick - host->startTick()) * trackItem(host)->width() /
                   (host->endTick() - host->startTick());
    }

    inline void setTrackStart(TracksRhiWidget *host, double tick) {
        auto *item = trackItem(host);
        item->setScrollOffset({trackSceneX(host, tick), item->scrollOffset().y()});
    }

    inline void setTrackHorizontalOffset(TracksRhiWidget *host, double x) {
        auto *item = trackItem(host);
        item->setScrollOffset({x, item->scrollOffset().y()});
    }

    inline void cancelTrackGesture(TracksRhiWidget *host) {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        if (auto *input = quickInputWindow(host))
            QCoreApplication::sendEvent(input, &escape);
    }

    // Re-read visible geometry after every edit; the clip can move between
    // tracks, disappear on undo, or be recreated with the same model id.
    struct TrackClipReference {
        TracksRhiWidget *host;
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
        auto *host = editor.findChild<TracksRhiWidget *>();
        if (!host || !appModel->findClipById(id))
            return std::nullopt;
        return TrackClipReference{host, id};
    }

    inline QQuickItem *trackTitleField(TracksRhiWidget *host) {
        return host->rootObject()->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
    }
}
