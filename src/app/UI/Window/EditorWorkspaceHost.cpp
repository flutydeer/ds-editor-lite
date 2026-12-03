#include "EditorWorkspaceHost.h"

#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/BottomPanelView.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDynamicPropertyChangeEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QWindow>

namespace {
    QSize paneHint(QWidget *widget, bool minimum) {
        if (!widget)
            return {0, 0};
        const auto hint = minimum ? widget->minimumSizeHint() : widget->sizeHint();
        return hint.expandedTo(widget->minimumSize()).boundedTo(widget->maximumSize());
    }
}

EditorWorkspaceHost::EditorWorkspaceHost(QWidget *parent)
    : QQuickWidget(parent) {
    // The panel's native parent must participate in RHI composition so Qt
    // releases its render targets and swapchain when it changes windows.
    setObjectName(QStringLiteral("editorWorkspaceScene"));
    // The document window owns the drag sequence and offers media to the canvas first.
    setAcceptDrops(false);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    enableQuickWidgetDirectTouch(*this);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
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
    if (auto *theme = ThemeManager::instance())
        connect(theme, &ThemeManager::themeChanged, this, &EditorWorkspaceHost::updateBackdrop);
    window()->installEventFilter(this);
    updateBackdrop();
}

EditorWorkspaceHost::~EditorWorkspaceHost() {
    for (auto *slot : m_slots)
        disconnect(slot, nullptr, this, nullptr);
    window()->removeEventFilter(this);
    if (m_pendingDisplayWindow)
        m_pendingDisplayWindow->removeEventFilter(this);
    // Destroy the editor while its QML slots and render control still exist.
    delete qobject_cast<BottomPanelView *>(editor());
    if (auto *tracks = trackEditor())
        tracks->attachQuickPresentation(nullptr);
}

void EditorWorkspaceHost::setTitle(QWidget *widget) { setWidget(Title, widget); }
void EditorWorkspaceHost::setTracks(QWidget *widget) { setWidget(Tracks, widget); }
void EditorWorkspaceHost::setEditor(QWidget *widget) { setWidget(Editor, widget); }
QWidget *EditorWorkspaceHost::editor() const { return m_widgets[Editor]; }

TrackEditorView *EditorWorkspaceHost::trackEditor() const {
    return qobject_cast<TrackEditorView *>(m_widgets[Tracks].data());
}

bool EditorWorkspaceHost::tracksHaveFocus() const {
    const auto *track = trackEditor();
    if (!track || !hasFocus() || !track->panelVisible())
        return false;
    const auto *item = track->quickContent();
    const auto *focused = quickWindow()->activeFocusItem();
    return focused == item || item->isAncestorOf(focused);
}

void EditorWorkspaceHost::setWidget(Slot slot, QWidget *widget) {
    if (m_widgets[slot] == widget)
        return;
    if (auto *old = m_widgets[slot].data()) {
        old->hide();
        if (slot == Tracks) {
            if (auto *tracks = trackEditor())
                tracks->attachQuickPresentation(nullptr);
        } else if (auto *panel = qobject_cast<BottomPanelView *>(old)) {
            panel->attachQuickPresentation(nullptr);
        }
        old->setParent(nullptr);
    }
    m_widgets[slot] = widget;
    if (widget)
        widget->setParent(this);
    if (slot == Tracks) {
        auto *tracks = trackEditor();
        if (tracks)
            tracks->attachQuickPresentation(m_slots[Tracks]);
        m_root->setProperty("hasTracks", widget != nullptr);
    } else if (slot == Editor) {
        m_root->setProperty("hasEditor", widget != nullptr);
        if (auto *panel = qobject_cast<BottomPanelView *>(widget))
            panel->attachQuickPresentation(editorPane());
    }
    const bool interactive = trackEditor() || qobject_cast<BottomPanelView *>(editor());
    setFocusPolicy(interactive ? Qt::StrongFocus : Qt::NoFocus);
    if (QGuiApplication::platformName() != QStringLiteral("cocoa")) {
        setAttribute(Qt::WA_AcceptTouchEvents, interactive);
        setAttribute(Qt::WA_TouchPadAcceptSingleTouchEvents, interactive);
    }
    updateHints();
    if (widget) {
        updatePane(slot);
        widget->show();
    }
    updateGeometry();
}

void EditorWorkspaceHost::moveEditorTo(EditorWorkspaceHost &destination) {
    auto *panel = editor();
    if (!panel || &destination == this)
        return;
    Q_ASSERT(!destination.editor());
    auto *sourceWindow = window();
    auto *targetWindow = destination.window();
    QPointer<QQuickItem> focus = quickWindow()->activeFocusItem();
    if (!focus || !editorPane()->isAncestorOf(focus))
        focus.clear();
    scheduleWindowHandoffFrame();
    destination.scheduleWindowHandoffFrame();
    const bool sourceUpdates = sourceWindow->updatesEnabled();
    const bool targetUpdates = targetWindow->updatesEnabled();
    sourceWindow->setUpdatesEnabled(false);
    targetWindow->setUpdatesEnabled(false);
    const auto resume = qScopeGuard([&] {
        sourceWindow->setUpdatesEnabled(sourceUpdates);
        targetWindow->setUpdatesEnabled(targetUpdates);
    });

    // Qt invalidates render-controlled items as it changes between the two
    // real backing stores. A temporary top-level parent has no such store.
    panel->hide();
    m_widgets[Editor] = nullptr;
    destination.setEditor(panel);
    m_root->setProperty("hasEditor", false);
    updateHints();
    updateGeometry();
    if (focus && focus->window() == destination.quickWindow() && focus->isVisible()) {
        destination.setFocus(Qt::OtherFocusReason);
        focus->forceActiveFocus(Qt::OtherFocusReason);
    }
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
    if (!m_root)
        return {};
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
        // A collapsed widget may enforce its own minimum size. Moving it out
        // of the workspace also keeps its children out of hit testing.
        if (slot == Editor && qobject_cast<BottomPanelView *>(widget) && item->height() > 0) {
            const auto size = item->size().toSize();
            widget->setGeometry(-qMax(size.width(), widget->minimumWidth()) - 1, 0,
                                size.width(), size.height());
        } else if ((slot == Tracks && trackEditor()) || item->height() <= 0)
            widget->move(-widget->width() - 1, -widget->height() - 1);
        else
            widget->setGeometry(QRect(item->position().toPoint(), item->size().toSize()));
    }
}

void EditorWorkspaceHost::updateBackdrop() {
    const auto *owner = window();
    auto color = owner->palette().color(QPalette::Window);
    if (const auto *theme = ThemeManager::instance()) {
        const auto themed = theme->semanticColor(QStringLiteral("surface.window"));
        if (themed.isValid())
            color = themed;
    }
    setClearColor(owner->property("transparentWindow").toBool() ? QColor(Qt::transparent) : color);
}

void EditorWorkspaceHost::scheduleWindowHandoffFrame() {
    auto *surface = window()->windowHandle();
    if (!surface || surface->surfaceType() != QSurface::MetalSurface ||
        QGuiApplication::platformName() != QStringLiteral("cocoa"))
        return;
    m_pendingDisplayWindow = surface;
    surface->installEventFilter(this);
    if (surface->isExposed())
        surface->requestUpdate();
}

bool EditorWorkspaceHost::event(QEvent *event) {
    if (event->type() == QEvent::LayoutRequest && m_root) {
        updateHints();
        updateGeometry();
    }
    if ((trackEditor() && m_slots[Tracks]->isVisible()) ||
        (qobject_cast<BottomPanelView *>(editor()) && editorPane()->isVisible())) {
        switch (event->type()) {
            case QEvent::ContextMenu:
            case QEvent::NativeGesture:
            case QEvent::TabletPress:
            case QEvent::TabletMove:
            case QEvent::TabletRelease:
                event->ignore();
                QCoreApplication::sendEvent(quickWindow(), event);
                if (event->isAccepted())
                    return true;
                break;
            default:
                break;
        }
    }
    return QQuickWidget::event(event);
}

bool EditorWorkspaceHost::routeTrackDrop(QEvent *event) {
    if (!trackEditor())
        return false;
    const auto leave = [this] {
        QDragLeaveEvent leave;
        QCoreApplication::sendEvent(quickWindow(), &leave);
    };
    if (event->type() == QEvent::DragLeave) {
        leave();
        return false;
    }
    auto *source = static_cast<QDropEvent *>(event);
    const auto *mime = source->mimeData();
    if (!mime->hasUrls())
        return false;

    const auto position = mapFrom(window(), source->position());
    auto *pane = m_slots[Tracks];
    if (!pane->isVisible() || !pane->contains(pane->mapFromScene(position))) {
        if (event->type() != QEvent::DragEnter)
            leave();
        return false;
    }
    const auto route = [this, source](QDropEvent &mapped) {
        mapped.setDropAction(source->dropAction());
        mapped.ignore();
        QCoreApplication::sendEvent(quickWindow(), &mapped);
        if (!mapped.isAccepted())
            return false;
        source->setDropAction(mapped.dropAction());
        source->accept();
        return true;
    };
    switch (event->type()) {
        case QEvent::DragEnter: {
            QDragEnterEvent enter(position.toPoint(), source->possibleActions(), mime,
                                  source->buttons(), source->modifiers());
            return route(enter);
        }
        case QEvent::DragMove: {
            QDragMoveEvent move(position.toPoint(), source->possibleActions(), mime,
                               source->buttons(), source->modifiers());
            return route(move);
        }
        case QEvent::Drop: {
            QDropEvent drop(position, source->possibleActions(), mime, source->buttons(),
                            source->modifiers());
            return route(drop);
        }
        default:
            return false;
    }
}

bool EditorWorkspaceHost::eventFilter(QObject *watched, QEvent *event) {
    if (auto *surface = m_pendingDisplayWindow.data()) {
        // Cocoa delivers a native update when its Metal layer is available after
        // a window handoff. Keep widget damage pending until that display cycle.
        if (watched == window() && event->type() == QEvent::UpdateRequest) {
            if (surface->isExposed())
                surface->requestUpdate();
            return true;
        }
        if (watched == surface && surface->isExposed()) {
            if (event->type() == QEvent::Expose)
                surface->requestUpdate();
            if (event->type() == QEvent::UpdateRequest) {
                surface->removeEventFilter(this);
                m_pendingDisplayWindow = nullptr;
                QEvent flush(QEvent::UpdateRequest);
                QCoreApplication::sendEvent(window(), &flush);
                return true;
            }
        }
    }
    if (watched == window()) {
        switch (event->type()) {
            case QEvent::DragEnter:
            case QEvent::DragMove:
            case QEvent::DragLeave:
            case QEvent::Drop:
                if (routeTrackDrop(event))
                    return true;
                break;
            case QEvent::WindowDeactivate:
                if (trackEditor()) {
                    QEvent deactivate(QEvent::WindowDeactivate);
                    QCoreApplication::sendEvent(quickWindow(), &deactivate);
                }
                break;
            default:
                break;
        }
    }
    if (watched == window() &&
        (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange ||
         (event->type() == QEvent::DynamicPropertyChange &&
          static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "transparentWindow")))
        updateBackdrop();
    return QQuickWidget::eventFilter(watched, event);
}
