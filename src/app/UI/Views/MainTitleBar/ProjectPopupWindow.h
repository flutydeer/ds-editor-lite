#pragma once

#include "UI/Views/Common/EditorPopupWindow.h"
#include <QPointer>
#include <QList>
#include <functional>

class DocumentWorkflowController;
class TitleBarComboBox;

struct RecentProject {
    Q_GADGET
    Q_PROPERTY(QString path MEMBER path)
    Q_PROPERTY(QString name MEMBER name)
    Q_PROPERTY(bool current MEMBER current)
public:
    QString path;
    QString name;
    bool current = false;

    bool operator==(const RecentProject &) const = default;
};

class ProjectPopupWindow final : public EditorPopupWindow {
    Q_OBJECT
    Q_PROPERTY(QList<RecentProject> recentProjects MEMBER m_recentProjects NOTIFY recentProjectsChanged)
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(QFont currentProjectFont READ currentProjectFont NOTIFY appearanceChanged)
    Q_PROPERTY(bool nativePopupFrame READ nativePopupFrame NOTIFY appearanceChanged)

public:
    explicit ProjectPopupWindow(TitleBarComboBox &selector);
    void showAt(QQuickItem &anchor, bool keyboard);
    Q_INVOKABLE void dismiss(bool restoreFocus = true);

    Q_INVOKABLE void requestNewProject();
    Q_INVOKABLE void requestOpenProject();
    Q_INVOKABLE void requestRecentProject(const QString &path);
    Q_INVOKABLE void revealRecentProject(const QString &path);
    Q_INVOKABLE void removeRecentProject(const QString &path);

signals:
    void focusRequested(bool keyboard);
    void closingPopup();
    void escapePressed();
    void recentProjectsChanged();
    void appearanceChanged();
    void newProjectRequested();
    void openProjectRequested();
    void recentProjectRequested(const QString &path);

protected:
    bool eventFilter(QObject *receiver, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QFont controlFont() const;
    QFont currentProjectFont() const;
    bool nativePopupFrame() const;
    bool isCurrentPath(const QString &path) const;
    void refreshRecentProjects();
    void syncGeometry();
    void restoreEditorFocus();
    void runAfterClose(std::function<void()> command);

    TitleBarComboBox &m_selector;
    QPointer<DocumentWorkflowController> m_workflow;
    QPointer<QQuickItem> m_anchor;
    QPointer<QQuickItem> m_previousQuickFocus;
    QList<RecentProject> m_recentProjects;
    bool m_restoreFocus = true;
};
