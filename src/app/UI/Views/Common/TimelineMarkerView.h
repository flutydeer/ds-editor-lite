#pragma once

#include "TimelineMarkerEditor.h"
#include <QQuickView>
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

class TimelineMarkerPopup : public QQuickView {
    Q_OBJECT
public:
    TimelineMarkerPopup(TimelineMarkerEditor::Kind kind, QWidget *owner);
    void showAt(const QPoint &globalPos);

protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    TimelineMarkerEditor *const m_editor;

private:
    QWidget *const m_owner;
};
