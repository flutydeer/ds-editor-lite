#include "ProjectPopupWindow.h"

#include "TitleBarComboBox.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"
#include "UI/Utils/PopupFocus.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <QMCore/qmsystem.h>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QScreen>
#include <algorithm>

ProjectPopupWindow::ProjectPopupWindow(TitleBarComboBox &selector)
    : m_selector(selector) {
    QObject::setParent(&selector);
    const SingletonRegistry::Scope scope(ObjectContext::of(&selector));
    ObjectContext::bind(this);
    m_workflow = documentWorkflowController;
    if (m_workflow) {
        connect(m_workflow, &DocumentWorkflowController::recentProjectFilesChanged,
                this, &ProjectPopupWindow::refreshRecentProjects);
        connect(m_workflow, &DocumentWorkflowController::documentIdentityChanged,
                this, &ProjectPopupWindow::refreshRecentProjects);
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ProjectPopupWindow::appearanceChanged);
    connect(&selector, &TitleBarComboBox::fontChanged, this, &ProjectPopupWindow::appearanceChanged);
    createForm(QUrl(QStringLiteral("qrc:/ui/ProjectPopup.qml")),
               {{"controller", QVariant::fromValue(static_cast<QObject *>(this))}});
    if (auto *content = rootObject()) {
        connect(content, &QQuickItem::implicitHeightChanged, this, [this] {
            if (isVisible())
                syncGeometry();
        });
    }
}

QFont ProjectPopupWindow::controlFont() const {
    return m_selector.font();
}

QFont ProjectPopupWindow::currentProjectFont() const {
    auto font = controlFont();
    font.setBold(true);
    return font;
}

bool ProjectPopupWindow::isCurrentPath(const QString &path) const {
    const auto current = m_workflow ? m_workflow->projectPath() : QString();
    return !current.isEmpty() && DocumentWorkflowPathUtils::projectPathsEqual(
                                     DocumentWorkflowPathUtils::normalizedProjectPath(path),
                                     DocumentWorkflowPathUtils::normalizedProjectPath(current));
}

void ProjectPopupWindow::refreshRecentProjects() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    const auto paths = m_workflow ? m_workflow->recentProjectFiles() : QStringList();
    QList<RecentProject> projects;
    for (const auto &path : paths.first(std::min(qsizetype{5}, paths.size()))) {
        projects.append(RecentProject{path, QFileInfo(path).completeBaseName(), isCurrentPath(path)});
    }
    if (projects == m_recentProjects)
        return;
    m_recentProjects = std::move(projects);
    emit recentProjectsChanged();
}

void ProjectPopupWindow::showAt(QQuickItem &anchor, bool keyboard) {
    auto *owner = anchor.window();
    auto *content = rootObject();
    if (isVisible() || !owner || !content)
        return;
    m_anchor = &anchor;
    m_restoreFocus = true;
    m_previousQuickFocus = owner->activeFocusItem();
    refreshRecentProjects();
    if (!ensureOverlay(owner))
        return;
    syncGeometry();
    openOverlay(m_anchor->mapToScene(QPointF(0, m_anchor->height())));
    emit focusRequested(keyboard);
}

void ProjectPopupWindow::syncGeometry() {
    if (!m_anchor || !ownerWindow())
        return;
    setOverlayPosition(m_anchor->mapToScene(QPointF(0, m_anchor->height())));
}

void ProjectPopupWindow::dismiss(bool restoreFocus) {
    m_restoreFocus = restoreFocus;
    close();
}

void ProjectPopupWindow::popupClosed() {
    emit closingPopup();
    if (m_restoreFocus)
        QMetaObject::invokeMethod(this, &ProjectPopupWindow::restoreEditorFocus,
                                  Qt::QueuedConnection);
}

void ProjectPopupWindow::restoreEditorFocus() {
    if (isVisible())
        return;
    auto *item = m_previousQuickFocus.data();
    PopupFocus::restore(ownerWindow(),
                        item && m_anchor && item->window() == m_anchor->window() ? item : nullptr);
}

void ProjectPopupWindow::runAfterClose(std::function<void()> command) {
    dismiss();
    QMetaObject::invokeMethod(this, [this, command = std::move(command)] {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        command();
    }, Qt::QueuedConnection);
}

void ProjectPopupWindow::requestNewProject() {
    runAfterClose([this] { emit newProjectRequested(); });
}

void ProjectPopupWindow::requestOpenProject() {
    runAfterClose([this] { emit openProjectRequested(); });
}

void ProjectPopupWindow::requestRecentProject(const QString &path) {
    runAfterClose([this, path] { emit recentProjectRequested(path); });
}

void ProjectPopupWindow::revealRecentProject(const QString &path) {
    QM::reveal(QFileInfo(path).absoluteFilePath());
}

void ProjectPopupWindow::removeRecentProject(const QString &path) {
    QMetaObject::invokeMethod(this, [this, path] {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        if (m_workflow && !isCurrentPath(path))
            m_workflow->removeRecentProjectFile(path);
    }, Qt::QueuedConnection);
}
