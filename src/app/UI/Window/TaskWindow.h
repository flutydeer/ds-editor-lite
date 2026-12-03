#ifndef TASKWINDOW_H
#define TASKWINDOW_H

#include "Base/Window.h"

class TaskWindow : public Window {
    Q_OBJECT

public:
    explicit TaskWindow(QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *event) override;

private:
    void retranslateUi();
};

#endif // TASKWINDOW_H
