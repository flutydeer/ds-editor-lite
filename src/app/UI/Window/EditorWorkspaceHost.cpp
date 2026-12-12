#include "EditorWorkspaceHost.h"

#include "UI/Views/BottomPanelView.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QQuickItem>
#include <QWKQuick/quickwindowagent.h>

namespace {
    template <class Pane> QSize paneHint(Pane *pane, bool minimum) {
        if (!pane)
            return {0, 0};
        return minimum ? pane->minimumSizeHint() : pane->sizeHint();
    }
}

EditorWorkspaceHost::EditorWorkspaceHost() : QQuickView(&sharedEditorQmlEngine(), nullptr) {
    ObjectContext::bind(this);
    setObjectName(QStringLiteral("editorWorkspaceScene"));
    setResizeMode(QQuickView::SizeRootObjectToView);
    setInitialProperties({{"host", QVariant::fromValue(this)}});
    setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
    if (!rootObject() || !m_titlePane || !m_trackPane || !m_editorPane)
        qFatal("The editor workspace could not attach its panes");
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &EditorWorkspaceHost::updateBackdrop);
    updateBackdrop();
}

EditorWorkspaceHost::~EditorWorkspaceHost() {
    // Controllers release their items while the owning scene is still alive.
    disconnect(m_editorHints);
    if (m_titleBar)
        disconnect(m_titleBar, nullptr, this, nullptr);
    if (m_tracks)
        disconnect(m_tracks, nullptr, this, nullptr);
    delete m_editor;
    delete m_tracks;
    delete m_titleBar;
}

void EditorWorkspaceHost::attachPanes(QQuickItem *title, QQuickItem *tracks, QQuickItem *editor) {
    m_titlePane = title;
    m_trackPane = tracks;
    m_editorPane = editor;
}

void EditorWorkspaceHost::setTitleBar(MainTitleBar *bar, bool nativeFrame) {
    m_nativeFrame = nativeFrame;
#ifdef Q_OS_MAC
    if (!nativeFrame)
        setFlags(flags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
#endif
    m_titleBar = bar;
    connect(bar, &MainTitleBar::layoutHintsChanged, this, &EditorWorkspaceHost::layoutHintsChanged);
    bar->attachQuickPresentation(titlePane());
    emit layoutHintsChanged();
    if (nativeFrame)
        return;
    auto *agent = new QWK::QuickWindowAgent(this);
    agent->setup(this);
    agent->setTitleBar(bar->quickTitleBarItem());
    using Role = WindowControl;
    if (bar->quickSystemButton(Role::Close)) {
        agent->setSystemButton(QWK::WindowAgentBase::Minimize, bar->quickSystemButton(Role::Minimize));
        agent->setSystemButton(QWK::WindowAgentBase::Maximize, bar->quickSystemButton(Role::Maximize));
        agent->setSystemButton(QWK::WindowAgentBase::Close, bar->quickSystemButton(Role::Close));
    }
#ifdef Q_OS_MAC
    // Release the native title-bar observer with the scene, while its Cocoa view still exists.
    agent->setParent(rootObject());
    agent->setSystemButtonArea(bar->quickTrafficLightArea());
    WindowFrameUtils::mergeTitleBarIntoContent(*this);
#endif
    for (auto *item : bar->quickInteractiveItems())
        agent->setHitTestVisible(item);
}

void EditorWorkspaceHost::setTracks(TrackEditorView *tracks) {
    Q_ASSERT(!m_tracks);
    m_tracks = tracks;
    m_tracks->setParent(this);
    m_tracks->attachQuickPresentation(m_trackPane);
    connect(m_tracks, &PanelView::layoutHintsChanged, this, &EditorWorkspaceHost::layoutHintsChanged);
    emit layoutHintsChanged();
}

void EditorWorkspaceHost::setEditor(BottomPanelView *panel) {
    Q_ASSERT(!m_editor);
    m_editor = panel;
    panel->setParent(this);
    panel->attachQuickPresentation(editorPane());
    m_editorHints = connect(panel, &PanelView::layoutHintsChanged, this, &EditorWorkspaceHost::layoutHintsChanged);
    emit layoutHintsChanged();
}

bool EditorWorkspaceHost::tracksHaveFocus() const {
    const auto *track = m_tracks;
    if (!track || !track->panelVisible() || !isActive())
        return false;
    const auto *item = track->quickContent();
    const auto *focused = activeFocusItem();
    return focused && (focused == item || item->isAncestorOf(focused));
}

void EditorWorkspaceHost::moveEditorTo(EditorWorkspaceHost &destination) {
    auto *panel = m_editor;
    if (!panel || &destination == this)
        return;
    Q_ASSERT(!destination.editor());
    QPointer<QQuickItem> focus = activeFocusItem();
    if (!focus || !editorPane()->isAncestorOf(focus))
        focus.clear();
    disconnect(m_editorHints);
    m_editor = nullptr;
    destination.setEditor(panel);
    emit layoutHintsChanged();
    if (focus && focus->window() == &destination && focus->isVisible())
        focus->forceActiveFocus(Qt::OtherFocusReason);
    update();
    destination.update();
}

void EditorWorkspaceHost::setPanelsVisible(bool tracks, bool editor) {
    emit panelVisibilityRequested(tracks, editor);
}

QList<int> EditorWorkspaceHost::panelSizes() const {
    return {qRound(m_trackPane->height()), qRound(m_editorPane->height())};
}

int EditorWorkspaceHost::titleHeight() const { return paneHint(m_titleBar, false).height(); }
int EditorWorkspaceHost::minimumTrackHeight() const { return paneHint(m_tracks, true).height(); }
int EditorWorkspaceHost::minimumEditorHeight() const { return paneHint(m_editor, true).height(); }
int EditorWorkspaceHost::preferredTrackHeight() const { return paneHint(m_tracks, false).height(); }

QSize EditorWorkspaceHost::combinedHint(bool minimum) const {
    const auto title = paneHint(m_titleBar, minimum);
    const auto top = paneHint(m_tracks, minimum);
    const auto bottom = paneHint(m_editor, minimum);
    const int inset = panelInset();
    const int gap = hasTracks() && hasEditor() ? dividerHeight() : 0;
    return {qMax(title.width(), qMax(top.width(), bottom.width()) + 2 * inset),
            title.height() + top.height() + bottom.height() + gap + inset};
}

QSize EditorWorkspaceHost::sizeHint() const { return combinedHint(false); }
QSize EditorWorkspaceHost::minimumSizeHint() const { return combinedHint(true); }

void EditorWorkspaceHost::updateBackdrop() {
    setColor(ThemeManager::instance()->semanticColor(ThemeToken::SurfaceWindow));
    if (handle())
        WindowFrameUtils::applyFrameEffects(*this);
}

bool EditorWorkspaceHost::event(QEvent *event) {
    switch (event->type()) {
        case QEvent::DragEnter:
        case QEvent::Drop: {
            event->ignore();
            QQuickView::event(event);
            if (!event->isAccepted()) {
                if (event->type() == QEvent::Drop)
                    dropEvent(static_cast<QDropEvent *>(event));
                else
                    dragEnterEvent(static_cast<QDragEnterEvent *>(event));
            }
            return event->isAccepted();
        }
        case QEvent::Show:
        case QEvent::WindowActivate:
            if (event->type() == QEvent::WindowActivate)
                Toast::setPresentationWindow(this);
            WindowFrameUtils::applyFrameEffects(*this);
            if (!m_nativeFrame)
                WindowFrameUtils::mergeTitleBarIntoContent(*this);
            break;
        default:
            break;
    }
    return QQuickView::event(event);
}
