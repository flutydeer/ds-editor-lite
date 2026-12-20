#include "ParamCurveModel.h"

ParamCurveModel::ParamCurveModel(const ParamProperties &properties, bool background,
                                 QObject *parent)
    : QObject(parent), ParamCurveLayer(properties), m_background(background) {
}

void ParamCurveModel::setTrackColorIndex(int index) {
    if (m_trackColorIndex != index) {
        m_trackColorIndex = index;
        emit changed();
    }
}

void ParamCurveModel::applyCurveCursor(std::optional<Qt::CursorShape> shape) {
    emit cursorChanged(QCursor(shape.value_or(Qt::ArrowCursor)));
}

void ParamCurveModel::notifyEdit(EditNotification stage) {
    switch (stage) {
        case EditNotification::Started:
            emit editStarted();
            break;
        case EditNotification::Committed:
            emit editCommitted();
            break;
        case EditNotification::Discarded:
            emit editDiscarded();
            break;
    }
}
