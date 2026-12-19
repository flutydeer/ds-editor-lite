#pragma once

#include "../TestSupport/QuickEditorWindow.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <QApplication>
#include <QMouseEvent>

namespace ParameterInputs {
    inline SingingClip *defaultSingingClip(AppModel &model) {
        for (const auto *track : model.tracks()) {
            for (auto *clip : track->clips()) {
                if (auto *singing = dynamic_cast<SingingClip *>(clip))
                    return singing;
            }
        }
        return nullptr;
    }

    struct ParameterEditorFixture {
        explicit ParameterEditorFixture(SingingClip *clip)
            : view(foregroundProperties, backgroundProperties, window.contentItem()),
              foreground(view.foregroundLayer()) {
            view.setForeground(ParamInfo::MouthOpening, foregroundProperties);
            view.setDataContext(clip);
            view.setEditMode(ParamEditorEditMode::Draw);
            view.setSize({900, 300});
            TestSupport::showQuickEditorWindow(window, {900, 300});
            view.forceActiveFocus();
        }

        ~ParameterEditorFixture() {
            view.setDataContext(nullptr);
            QCursor::setPos(originalCursor);
        }

        QPoint pointFor(int tick, double value) const {
            const auto visible = view.visibleRect();
            const auto ratio = (tick - view.startTick()) / (view.endTick() - view.startTick());
            return QPointF(ratio * visible.width(),
                           foreground->sceneYForValue(value) - visible.top()).toPoint();
        }

        void moveWithButton(const QPoint &position, Qt::MouseButton button = Qt::LeftButton) {
            QMouseEvent event(QEvent::MouseMove, QPointF(position),
                              QPointF(window.mapToGlobal(position)), Qt::NoButton, button,
                              Qt::NoModifier);
            QApplication::sendEvent(&window, &event);
        }

        MouthOpeningParamProperties foregroundProperties;
        TensionParamProperties backgroundProperties;
        QQuickWindow window;
        ParamEditorCanvas view;
        ParamCurveModel *foreground;
        const QPoint originalCursor = QCursor::pos();
    };
}
