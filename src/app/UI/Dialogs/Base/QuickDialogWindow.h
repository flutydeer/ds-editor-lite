#pragma once

#include <lite/GUI/Utils/WindowOwner.h>
#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickView>
#include <QVariantMap>
#include <memory>

namespace WindowDialogs {
    class ProjectModalScope;
}

class QuickDialogWindow : public QQuickView, private IAnimatable {
    Q_OBJECT
public:
    explicit QuickDialogWindow(WindowDialogs::Owner owner = {});
    ~QuickDialogWindow() override;
    QQuickItem *bodyItem() const { return m_body; }
    void setProjectModal();

signals:
    void closed();

protected:
    QuickDialogWindow(QQmlEngine &engine, WindowDialogs::Owner owner);
    QQuickItem *setBodySource(const QUrl &source, const QVariantMap &properties = {});
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool event(QEvent *event) override;

private:
    void initialize(WindowDialogs::Owner owner);
    void initializeScene();
    void updateAppearance();
    void afterSetAnimationEnabled(bool) override { updateAppearance(); }
    void afterSetTimeScale(double) override { updateAppearance(); }
    QQuickItem *m_body = nullptr;
    bool m_nativeFrame = true;
    bool m_placed = false;
    bool m_projectModal = false;
    std::unique_ptr<WindowDialogs::ProjectModalScope> m_modalScope;
};
