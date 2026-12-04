#include "ProjectPopupWindow.h"

#include "TitleBarQuickView.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Controller/DocumentWorkflow/DocumentWorkflowPathUtils.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <lite/Support/SystemUtils.h>

#include <QMCore/qmsystem.h>
#include <QApplication>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QScreen>
#include <algorithm>

namespace {
    QColor popupColor() {
        return ThemeManager::instance()->semanticColor(QStringLiteral("surface.popup"));
    }

    void makeOpaque(QQuickWindow &window) {
        window.setColor(popupColor());
        if (window.handle())
            return;
        auto format = window.format();
        format.setAlphaBufferSize(0);
        window.setFormat(format);
    }

    bool belongsTo(const QWindow *window, const QWindow *owner) {
        for (; window; window = window->transientParent()) {
            if (window == owner)
                return true;
        }
        return false;
    }
}

ProjectPopupWindow::ProjectPopupWindow(QWidget &selector)
    : QQuickView(&sharedEditorQmlEngine(), nullptr), m_selector(selector) {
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
    setFlags(Qt::Popup | Qt::NoDropShadowWindowHint);
    setResizeMode(SizeRootObjectToView);
    installEditorQuickIcons(*engine());
    if (nativePopupFrame())
        makeOpaque(*this);
    else
        setColor(popupColor());
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        setColor(popupColor());
        emit appearanceChanged();
    });
    selector.installEventFilter(this);
    setInitialProperties({{"controller", QVariant::fromValue(static_cast<QObject *>(this))}});
    setSource(QUrl(QStringLiteral("qrc:/ui/ProjectPopup.qml")));
    if (auto *content = rootObject()) {
        connect(content, &QQuickItem::implicitHeightChanged, this, [this] {
            if (isVisible())
                syncGeometry();
        });
    }
}

QVariantMap ProjectPopupWindow::colors() const {
    const auto *theme = ThemeManager::instance();
    QVariantMap values;
    for (const auto token : {"surface.popup", "text.primary", "text.secondary", "text.accent",
                             "icon.primary", "icon.disabled", "control.fill.default",
                             "control.fill.hover", "control.fill.pressed", "control.border.default",
                             "control.border.focus", "control.foreground.default",
                             "control.foreground.pressed", "control.foreground.disabled",
                             "border.subtle", "tooltip.text", "tooltip.background",
                             "tooltip.border"}) {
        values.insert(QString::fromLatin1(token), theme->semanticColor(QString::fromLatin1(token)));
    }
    return values;
}

QFont ProjectPopupWindow::controlFont() const {
    return m_selector.font();
}

QFont ProjectPopupWindow::currentProjectFont() const {
    auto font = controlFont();
    font.setBold(true);
    return font;
}

bool ProjectPopupWindow::nativePopupFrame() const {
#ifdef Q_OS_WIN
    return QGuiApplication::platformName() == QStringLiteral("windows") &&
           SystemUtils::isWindows11() && popupColor().alpha() == 255;
#else
    return false;
#endif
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
    QVariantList projects;
    for (const auto &path : paths.first(std::min(qsizetype{5}, paths.size()))) {
        projects.append(QVariantMap{{"path", path},
                                    {"name", QFileInfo(path).completeBaseName()},
                                    {"current", isCurrentPath(path)}});
    }
    if (projects == m_recentProjects)
        return;
    m_recentProjects = std::move(projects);
    emit recentProjectsChanged();
}

void ProjectPopupWindow::showAt(QQuickItem &anchor, bool keyboard) {
    auto *owner = TitleBarQuickView::visualWindow(anchor);
    auto *content = rootObject();
    if (isVisible() || !owner || !content)
        return;
    m_anchor = &anchor;
    setTransientParent(owner);
    m_restoreFocus = true;
    auto *focused = QApplication::focusWidget();
    m_previousWidgetFocus = focused && focused->window()->windowHandle() == owner ? focused : nullptr;
    auto *quickHost = qobject_cast<QQuickWidget *>(m_previousWidgetFocus.data());
    auto *scene = anchor.window();
    if (scene == owner || (quickHost && quickHost->quickWindow() == scene))
        m_previousQuickFocus = scene->activeFocusItem();
    else
        m_previousQuickFocus.clear();
    refreshRecentProjects();
    syncGeometry();
    show();
    raise();
    requestActivate();
    if (nativePopupFrame())
        WindowFrameUtils::applyPopupEffects(*this);
    QMetaObject::invokeMethod(content, "focusInitialControl", Q_ARG(bool, keyboard));
    qGuiApp->installEventFilter(this);
}

void ProjectPopupWindow::syncGeometry() {
    if (!m_anchor || !transientParent())
        return;
    const auto point = m_anchor->mapToGlobal(QPointF(0, m_anchor->height())).toPoint();
    const auto *content = rootObject();
    auto *target = QGuiApplication::screenAt(point);
    if (!target)
        target = transientParent()->screen();
    if (!target)
        return;
    const auto available = target->availableGeometry();
    const QSize requested(qCeil(content->implicitWidth()), qCeil(content->implicitHeight()));
    const auto extent = requested.boundedTo(available.size());
    const auto x = std::clamp(point.x(), available.left(), available.right() - extent.width() + 1);
    const auto y = std::clamp(point.y(), available.top(), available.bottom() - extent.height() + 1);
    setScreen(target);
    setGeometry(QRect(QPoint(x, y), extent));
}

void ProjectPopupWindow::dismiss(bool restoreFocus) {
    m_restoreFocus = restoreFocus;
    close();
}

bool ProjectPopupWindow::event(QEvent *event) {
    if (event->type() == QEvent::WindowDeactivate && isVisible()) {
        QMetaObject::invokeMethod(this, [this] {
            if (isVisible() && !belongsTo(QGuiApplication::focusWindow(), this))
                dismiss(false);
        }, Qt::QueuedConnection);
    }
    return QQuickView::event(event);
}

bool ProjectPopupWindow::eventFilter(QObject *receiver, QEvent *event) {
    const auto type = event->type();
    if (receiver == &m_selector) {
        if (type == QEvent::FontChange)
            emit appearanceChanged();
        else if (type == QEvent::LanguageChange)
            engine()->retranslate();
    }
    auto *window = qobject_cast<QWindow *>(receiver);
    if (!window || !isVisible())
        return false;
    if (window == transientParent() && (type == QEvent::Hide || type == QEvent::Close))
        dismiss(false);
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick)
        return false;
    const auto *mouse = static_cast<QMouseEvent *>(event);
    const auto global = mouse->globalPosition();
    if (geometry().contains(global.toPoint()) ||
        (window != this && belongsTo(window, this) && window->geometry().contains(global.toPoint())))
        return false;
    // Consume a press on the selector once so the window system cannot replay it as a reopen.
    const bool toggled = mouse->button() == Qt::LeftButton && m_anchor &&
                         m_anchor->contains(m_anchor->mapFromGlobal(global));
    dismiss(toggled);
    return toggled;
}

void ProjectPopupWindow::hideEvent(QHideEvent *event) {
    qGuiApp->removeEventFilter(this);
    if (auto *content = rootObject())
        QMetaObject::invokeMethod(content, "closeMoreMenu");
    QQuickView::hideEvent(event);
    if (m_restoreFocus)
        QMetaObject::invokeMethod(this, &ProjectPopupWindow::restoreEditorFocus,
                                  Qt::QueuedConnection);
}

void ProjectPopupWindow::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        bool closedMore = false;
        QMetaObject::invokeMethod(rootObject(), "closeMoreMenu", Q_RETURN_ARG(bool, closedMore));
        if (!closedMore)
            dismiss();
        event->accept();
        return;
    }
    QQuickView::keyPressEvent(event);
}

void ProjectPopupWindow::restoreEditorFocus() {
    auto *owner = transientParent();
    auto *active = QGuiApplication::focusWindow();
    if (isVisible() || !owner || !owner->isVisible() || QApplication::activeModalWidget() ||
        (active && active != owner && (active->type() != Qt::Popup || active->isVisible())))
        return;
    if (QGuiApplication::applicationState() == Qt::ApplicationActive)
        owner->requestActivate();
    if (auto *widget = m_previousWidgetFocus.data(); widget && widget->isVisible())
        widget->setFocus(Qt::PopupFocusReason);
    if (auto *item = m_previousQuickFocus.data();
        item && m_anchor && item->isVisible() && item->isEnabled() &&
        item->window() == m_anchor->window())
        item->forceActiveFocus(Qt::PopupFocusReason);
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

void ProjectPopupWindow::prepareMenuSurface(QQuickItem *content) const {
    auto *window = content ? content->window() : nullptr;
    if (window && window != this && nativePopupFrame())
        makeOpaque(*window);
}

void ProjectPopupWindow::applyMenuFrame(QQuickItem *content) const {
    auto *window = content ? content->window() : nullptr;
    if (window && window != this && nativePopupFrame())
        WindowFrameUtils::applyPopupEffects(*window);
}
