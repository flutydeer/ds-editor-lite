#pragma once

#include <QPointer>
#include <QQuickView>

class EditorPopupWindow : public QQuickView {
    Q_OBJECT
public:
    void warmUpOffscreen(QQuickWindow *owner = nullptr);
    [[nodiscard]] bool isWarmedUp() const { return m_warmedUp; }

protected:
    EditorPopupWindow();
    virtual bool prepareWarmUpContent();
    [[nodiscard]] bool isWarmingUp() const { return m_warmingUp; }
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    QQuickWindow *ownerWindow() const;
    QPointer<QQuickWindow> m_warmupOwner;
    bool m_warmedUp = false;
    bool m_warmingUp = false;
};
