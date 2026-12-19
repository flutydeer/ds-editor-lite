#pragma once

#include <lite/GUI/Utils/WindowOwner.h>
#include <QQuickItem>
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
    Q_PROPERTY(bool frameActive MEMBER m_frameActive NOTIFY frameActiveChanged)
    Q_PROPERTY(double motionScale READ motionScale NOTIFY motionScaleChanged)
public:
    enum class Frame { Application, Native };
    explicit QuickDialogWindow(WindowDialogs::Owner owner = {});
    ~QuickDialogWindow() override;
    QQuickItem *bodyItem() const { return m_body; }
    void setProjectModal(bool enabled = true);
    void setShowWithoutActivating();
    Q_INVOKABLE void attachFrame(QQuickItem *pane, QQuickItem *titleBar, QQuickItem *systemArea);

signals:
    void closed();
    void frameActiveChanged();
    void motionScaleChanged();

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
    void installCustomFrame();
    double motionScale() const { return animationEnabled() ? animationTimeScale() : 0.; }
    void updateAppearance();
    void afterSetAnimationEnabled(bool) override { emit motionScaleChanged(); }
    void afterSetTimeScale(double) override { emit motionScaleChanged(); }
    QQuickItem *m_bodyPane = nullptr;
    QQuickItem *m_titleBar = nullptr;
    QQuickItem *m_systemArea = nullptr;
    bool m_frameActive = false;
    QQuickItem *m_body = nullptr;
    bool m_nativeFrame = true;
    bool m_placed = false;
    bool m_projectModal = false;
    QEventLoop *m_modalLoop = nullptr;
    std::unique_ptr<WindowDialogs::ProjectModalScope> m_modalScope;
};
