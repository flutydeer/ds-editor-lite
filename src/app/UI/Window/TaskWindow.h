#ifndef TASKWINDOW_H
#define TASKWINDOW_H

#include <QQuickView>

class TaskWindow final : public QQuickView {
    Q_OBJECT

public:
    explicit TaskWindow(QWindow *owner = nullptr);

protected:
    bool event(QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void retranslateUi();
};

#endif // TASKWINDOW_H
