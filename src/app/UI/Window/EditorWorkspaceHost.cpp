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
    setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
    m_root = rootObject();
    if (!m_root)
        qFatal("The editor workspace could not be loaded");
    m_slots = {m_root->property("titlePane").value<QQuickItem *>(),
               m_root->property("trackPane").value<QQuickItem *>(),
               m_root->property("editorPane").value<QQuickItem *>()};
    connect(m_root, SIGNAL(panelsDragged(bool,bool)), this, SIGNAL(panelsDragged(bool,bool)));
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

void EditorWorkspaceHost::setTitleBar(MainTitleBar *bar, bool nativeFrame) {
    m_nativeFrame = nativeFrame;
#ifdef Q_OS_MAC
    if (!nativeFrame)
        setFlags(flags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
#endif
    m_titleBar = bar;
    connect(bar, &MainTitleBar::layoutHintsChanged, this, &EditorWorkspaceHost::updateHints);
    bar->attachQuickPresentation(titlePane());
    updateHints();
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
    agent->setParent(m_root);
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
    m_tracks->attachQuickPresentation(m_slots[Tracks]);
    connect(m_tracks, &PanelView::layoutHintsChanged, this, &EditorWorkspaceHost::updateHints);
    m_root->setProperty("hasTracks", true);
    updateHints();
}

void EditorWorkspaceHost::setEditor(BottomPanelView *panel) {
    Q_ASSERT(!m_editor);
    m_editor = panel;
    panel->setParent(this);
    panel->attachQuickPresentation(editorPane());
    m_editorHints = connect(panel, &PanelView::layoutHintsChanged, this, &EditorWorkspaceHost::updateHints);
    m_root->setProperty("hasEditor", true);
    updateHints();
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
    m_root->setProperty("hasEditor", false);
    updateHints();
    if (focus && focus->window() == &destination && focus->isVisible())
        focus->forceActiveFocus(Qt::OtherFocusReason);
    update();
    destination.update();
}

void EditorWorkspaceHost::setPanelsVisible(bool tracks, bool editor) {
    if (m_root->property("tracksShown").toBool() && m_root->property("editorShown").toBool() &&
        (!tracks || !editor) && m_root->property("split").toBool())
        m_root->setProperty("trackHeightAfterDrag", panelSizes().first());
    m_root->setProperty("tracksShown", tracks);
    m_root->setProperty("editorShown", editor);
}

QList<int> EditorWorkspaceHost::panelSizes() const {
    return {qRound(m_slots[Tracks]->height()), qRound(m_slots[Editor]->height())};
}

void EditorWorkspaceHost::updateHints() {
    m_root->setProperty("titleHeight", paneHint(m_titleBar, false).height());
    m_root->setProperty("minimumTrackHeight", paneHint(m_tracks, true).height());
    m_root->setProperty("minimumEditorHeight", paneHint(m_editor, true).height());
    m_root->setProperty("preferredTrackHeight", paneHint(m_tracks, false).height());
}

QSize EditorWorkspaceHost::combinedHint(bool minimum) const {
    const auto title = paneHint(m_titleBar, minimum);
    const auto top = paneHint(m_tracks, minimum);
    const auto bottom = paneHint(m_editor, minimum);
    const auto inset = m_root->property("inset").toInt();
    const auto gap = m_root->property("split").toBool() ? m_root->property("dividerHeight").toInt() : 0;
    return {qMax(title.width(), qMax(top.width(), bottom.width()) + 2 * inset),
            title.height() + top.height() + bottom.height() + gap + inset};
}

QSize EditorWorkspaceHost::sizeHint() const { return combinedHint(false); }
QSize EditorWorkspaceHost::minimumSizeHint() const { return combinedHint(true); }

void EditorWorkspaceHost::updateBackdrop() {
    setColor(ThemeManager::instance()->semanticColor(QStringLiteral("surface.window")));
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
