#pragma once

#include <lite/GUI/Utils/WindowOwner.h>
#include <lite/GUI/Animation/IAnimatable.h>
#include <QQuickView>
#include <QVariantMap>
#include <memory>

class QEventLoop;

namespace WindowDialogs {
    class ProjectModalScope;
}

class QuickDialogWindow : public QQuickView, private IAnimatable {
    Q_OBJECT
public:
    enum class Frame { Application, Native };
    explicit QuickDialogWindow(WindowDialogs::Owner owner = {});
    ~QuickDialogWindow() override;
    QQuickItem *bodyItem() const { return m_body; }
    void setProjectModal(bool enabled = true);
    void setShowWithoutActivating();

signals:
    void closed();

protected:
    QuickDialogWindow(QQmlEngine &engine, WindowDialogs::Owner owner, Frame frame = Frame::Application);
    QQuickItem *setBodySource(const QUrl &source, const QVariantMap &properties = {});
    qreal titleBarHeight() const;
    int focusedCommand(int fallback) const;
    bool runModal();
    void dismissWindow();
    virtual void placeInitialWindow();
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool event(QEvent *event) override;

private:
    void initialize(WindowDialogs::Owner owner, Frame frame);
    void initializeScene();
    QQuickItem *titleBarItem() const;
    void installCustomFrame();
    void updateAppearance();
    void afterSetAnimationEnabled(bool) override { updateAppearance(); }
    void afterSetTimeScale(double) override { updateAppearance(); }
    QQuickItem *m_body = nullptr;
    bool m_nativeFrame = true;
    bool m_placed = false;
    bool m_projectModal = false;
    QEventLoop *m_modalLoop = nullptr;
    std::unique_ptr<WindowDialogs::ProjectModalScope> m_modalScope;
};
