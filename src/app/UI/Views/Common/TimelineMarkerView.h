#pragma once

#include "TimelineMarkerEditor.h"
#include "TransportPopupWindow.h"
#include <QQuickWidget>

class TimelineMarkerView : public QQuickWidget {
    Q_OBJECT
public:
    TimelineMarkerView(TimelineMarkerEditor::Kind kind, QWidget *parent,
                       std::function<qint64()> now = {});
    QSize sizeHint() const override;
    bool finishEditing();
signals:
    void returnPressed();

protected:
    bool event(QEvent *event) override;
    TimelineMarkerEditor *const m_editor;
};

class TimelineMarkerPopup : public TransportPopupWindow {
    Q_OBJECT
public:
    TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QWidget *owner);
    void showAt(const QPoint &globalPos);

protected:
    TimelineMarkerEditor *const m_editor;
};
