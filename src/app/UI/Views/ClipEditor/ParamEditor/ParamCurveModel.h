#pragma once

#include "ParamCurveLayer.h"
#include <QCursor>
#include <QObject>

class ParamCurveModel final : public QObject, public ParamCurveLayer {
    Q_OBJECT
public:
    ParamCurveModel(const ParamProperties &properties, bool background, QObject *parent);
    void setTrackColorIndex(int index);

signals:
    void changed();
    void cursorChanged(QCursor cursor);
    void editStarted();
    void editCommitted();
    void editDiscarded();
    void editCompleted(const QList<DrawCurve *> &curves);

private:
    void notifyEdit(EditNotification stage) override;

    void publishEdit(const QList<DrawCurve *> &curves) override {
        emit editCompleted(curves);
    }

    void invalidateCurves() override {
        emit changed();
    }

    void applyCurveCursor(std::optional<Qt::CursorShape> shape) override;

    bool backgroundLayer() const override {
        return m_background;
    }

    int curveTrackColorIndex() const override {
        return m_trackColorIndex;
    }

    const bool m_background;
    int m_trackColorIndex = 0;
};
