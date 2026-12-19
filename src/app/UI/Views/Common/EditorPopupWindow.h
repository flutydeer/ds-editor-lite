#pragma once

#include <QQuickView>

class EditorPopupWindow : public QQuickView {
protected:
    EditorPopupWindow();
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;
};
