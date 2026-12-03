#include "EditorWorkspaceHost.h"

#include "UI/Views/BottomPanelView.h"
#include "UI/Views/Common/EditorShortcutUtils.h"
#include "UI/Views/MainTitleBar/MainTitleBar.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/ObjectContext.h>
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QLayout>
#include <QQuickItem>
#include <QWKQuick/quickwindowagent.h>

namespace {
    QSize paneHint(QWidget *widget, bool minimum) {
        if (!widget)
            return {0, 0};
        const auto hint = minimum ? widget->minimumSizeHint() : widget->sizeHint();
        return hint.expandedTo(widget->minimumSize()).boundedTo(widget->maximumSize());
    }
}

EditorWorkspaceHost::EditorWorkspaceHost() : m_controls(std::make_unique<QWidget>()) {
    ObjectContext::bind(this);
    ObjectContext::bind(controls());
    setObjectName(QStringLiteral("editorWorkspaceScene"));
    controls()->setAttribute(Qt::WA_DontShowOnScreen);
    controls()->setAttribute(Qt::WA_QuitOnClose, false);
    controls()->setProperty(EditorShortcutUtils::kEditorWindowProperty, true);
    setProperty(EditorShortcutUtils::kEditorWindowProperty, true);
    WindowDialogs::setPresentationWindow(*controls(), *this);
    connect(this, &QWindow::windowTitleChanged, controls(), &QWidget::setWindowTitle);
    connect(this, &QWindow::screenChanged, controls(), &QWidget::setScreen);
    ThemeManager::instance()->addStyleRoot(controls());
    setResizeMode(QQuickView::SizeRootObjectToView);
    setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
    m_root = rootObject();
    if (!m_root)
        qFatal("The editor workspace could not be loaded");
    m_slots = {m_root->property("titlePane").value<QQuickItem *>(),
               m_root->property("trackPane").value<QQuickItem *>(),
               m_root->property("editorPane").value<QQuickItem *>()};
    for (auto slot : {Title, Tracks, Editor}) {
        auto *item = m_slots[slot];
        const auto apply = [this, slot] { updatePane(slot); };
        connect(item, &QQuickItem::xChanged, this, apply);
        connect(item, &QQuickItem::yChanged, this, apply);
        connect(item, &QQuickItem::widthChanged, this, apply);
        connect(item, &QQuickItem::heightChanged, this, apply);
    }
    connect(m_root, SIGNAL(panelsDragged(bool,bool)), this, SIGNAL(panelsDragged(bool,bool)));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &EditorWorkspaceHost::updateBackdrop);
    controls()->installEventFilter(this);
    updateBackdrop();
}

EditorWorkspaceHost::~EditorWorkspaceHost() {
    for (auto *slot : m_slots)
        disconnect(slot, nullptr, this, nullptr);
    controls()->removeEventFilter(this);
    if (auto *bar = qobject_cast<MainTitleBar *>(m_widgets[Title].data()))
        bar->attachQuickPresentation(nullptr);
    // Release the controls while the scene and its rendering resources still exist.
    delete qobject_cast<BottomPanelView *>(editor());
    if (auto *tracks = qobject_cast<TrackEditorView *>(m_widgets[Tracks].data()))
        tracks->attachQuickPresentation(nullptr);
    ThemeManager::instance()->removeStyleRoot(controls());
}

void EditorWorkspaceHost::setTitleBar(MainTitleBar *bar, bool nativeFrame) {
    m_nativeFrame = nativeFrame;
#ifdef Q_OS_MAC
    if (!nativeFrame)
        setFlags(flags() | Qt::ExpandedClientAreaHint | Qt::NoTitleBarBackgroundHint);
#endif
    setWidget(Title, bar);
    bar->attachQuickPresentation(titlePane());
    if (nativeFrame)
        return;
    auto *agent = new QWK::QuickWindowAgent(this);
    agent->setup(this);
    agent->setTitleBar(bar->quickTitleBarItem());
    using Role = SystemWindowButton::Role;
    if (bar->quickSystemButton(Role::Close)) {
        agent->setSystemButton(QWK::WindowAgentBase::Minimize, bar->quickSystemButton(Role::Minimize));
        agent->setSystemButton(QWK::WindowAgentBase::Maximize, bar->quickSystemButton(Role::Maximize));
        agent->setSystemButton(QWK::WindowAgentBase::Close, bar->quickSystemButton(Role::Close));
    }
#ifdef Q_OS_MAC
    agent->setSystemButtonArea(bar->quickTrafficLightArea());
    WindowFrameUtils::mergeTitleBarIntoContent(*this);
#endif
    for (auto *item : bar->quickInteractiveItems())
        agent->setHitTestVisible(item);
}

void EditorWorkspaceHost::setTracks(TrackEditorView *tracks) { setWidget(Tracks, tracks); }
void EditorWorkspaceHost::setEditor(BottomPanelView *panel) { setWidget(Editor, panel); }
QWidget *EditorWorkspaceHost::editor() const { return m_widgets[Editor]; }

bool EditorWorkspaceHost::tracksHaveFocus() const {
    const auto *track = qobject_cast<TrackEditorView *>(m_widgets[Tracks].data());
    if (!track || !track->panelVisible() || !isActive())
        return false;
    const auto *item = track->quickContent();
    const auto *focused = activeFocusItem();
    return focused && (focused == item || item->isAncestorOf(focused));
}

void EditorWorkspaceHost::setWidget(Slot slot, QWidget *widget) {
    if (m_widgets[slot] == widget)
        return;
    Q_ASSERT(!m_widgets[slot]);
    m_widgets[slot] = widget;
    widget->setParent(controls());
    widget->ensurePolished();
    widget->show();
    if (slot == Tracks) {
        qobject_cast<TrackEditorView *>(widget)->attachQuickPresentation(m_slots[Tracks]);
        m_root->setProperty("hasTracks", true);
    } else if (slot == Editor) {
        qobject_cast<BottomPanelView *>(widget)->attachQuickPresentation(editorPane());
        m_root->setProperty("hasEditor", true);
    }
    updateHints();
    updatePane(slot);
}

void EditorWorkspaceHost::moveEditorTo(EditorWorkspaceHost &destination) {
    auto *panel = qobject_cast<BottomPanelView *>(editor());
    if (!panel || &destination == this)
        return;
    Q_ASSERT(!destination.editor());
    QPointer<QQuickItem> focus = activeFocusItem();
    if (!focus || !editorPane()->isAncestorOf(focus))
        focus.clear();
    m_widgets[Editor] = nullptr;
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
    m_root->setProperty("titleHeight", paneHint(m_widgets[Title], false).height());
    m_root->setProperty("minimumTrackHeight", paneHint(m_widgets[Tracks], true).height());
    m_root->setProperty("minimumEditorHeight", paneHint(m_widgets[Editor], true).height());
    m_root->setProperty("preferredTrackHeight", paneHint(m_widgets[Tracks], false).height());
}

QSize EditorWorkspaceHost::combinedHint(bool minimum) const {
    const auto title = paneHint(m_widgets[Title], minimum);
    const auto top = paneHint(m_widgets[Tracks], minimum);
    const auto bottom = paneHint(m_widgets[Editor], minimum);
    const auto inset = m_root->property("inset").toInt();
    const auto gap = m_root->property("split").toBool() ? m_root->property("dividerHeight").toInt() : 0;
    return {qMax(title.width(), qMax(top.width(), bottom.width()) + 2 * inset),
            title.height() + top.height() + bottom.height() + gap + inset};
}

QSize EditorWorkspaceHost::sizeHint() const { return combinedHint(false); }
QSize EditorWorkspaceHost::minimumSizeHint() const { return combinedHint(true); }

void EditorWorkspaceHost::updatePane(Slot slot) {
    if (auto *widget = m_widgets[slot].data()) {
        auto *item = m_slots[slot];
        widget->setGeometry(QRect(item->position().toPoint(), item->size().toSize()));
        if (auto *layout = widget->layout())
            layout->activate();
    }
}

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
        case QEvent::Resize:
            if (m_controls)
                controls()->resize(size());
            break;
        default:
            break;
    }
    return QQuickView::event(event);
}

bool EditorWorkspaceHost::eventFilter(QObject *watched, QEvent *event) {
    if (watched == controls() && event->type() == QEvent::LayoutRequest && m_root)
        updateHints();
    return QQuickView::eventFilter(watched, event);
}
