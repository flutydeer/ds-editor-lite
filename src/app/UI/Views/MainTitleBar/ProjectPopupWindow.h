#pragma once

#include <QPointer>
#include <QQuickView>
#include <QVariantList>
#include <functional>

class DocumentWorkflowController;
class QWidget;

class ProjectPopupWindow final : public QQuickView {
    Q_OBJECT
    Q_PROPERTY(QVariantList recentProjects MEMBER m_recentProjects NOTIFY recentProjectsChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(QFont currentProjectFont READ currentProjectFont NOTIFY appearanceChanged)
    Q_PROPERTY(bool nativePopupFrame READ nativePopupFrame NOTIFY appearanceChanged)

public:
    explicit ProjectPopupWindow(QWidget &selector);
    void showAt(QQuickItem &anchor, bool keyboard);
    void dismiss(bool restoreFocus = true);

    Q_INVOKABLE void requestNewProject();
    Q_INVOKABLE void requestOpenProject();
    Q_INVOKABLE void requestRecentProject(const QString &path);
    Q_INVOKABLE void revealRecentProject(const QString &path);
    Q_INVOKABLE void removeRecentProject(const QString &path);
    Q_INVOKABLE void prepareMenuSurface(QQuickItem *content) const;
    Q_INVOKABLE void applyMenuFrame(QQuickItem *content) const;

signals:
    void recentProjectsChanged();
    void appearanceChanged();
    void newProjectRequested();
    void openProjectRequested();
    void recentProjectRequested(const QString &path);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *receiver, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QVariantMap colors() const;
    QFont controlFont() const;
    QFont currentProjectFont() const;
    bool nativePopupFrame() const;
    bool isCurrentPath(const QString &path) const;
    void refreshRecentProjects();
    void syncGeometry();
    void restoreEditorFocus();
    void runAfterClose(std::function<void()> command);

    QWidget &m_selector;
    QPointer<DocumentWorkflowController> m_workflow;
    QPointer<QQuickItem> m_anchor;
    QPointer<QWidget> m_previousWidgetFocus;
    QPointer<QQuickItem> m_previousQuickFocus;
    QVariantList m_recentProjects;
    bool m_restoreFocus = true;
};
