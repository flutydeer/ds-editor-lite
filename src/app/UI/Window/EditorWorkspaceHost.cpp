#include "EditorWorkspaceHost.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QCoreApplication>
#include <QDynamicPropertyChangeEvent>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWidget>
#include <QResizeEvent>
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
    : QWidget(parent), m_view(new QQuickWidget(this)) {
    m_view->setObjectName(QStringLiteral("editorWorkspaceScene"));
    m_view->setFocusPolicy(Qt::NoFocus);
    m_view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    m_view->setSource(QUrl(QStringLiteral("qrc:/ui/EditorWorkspace.qml")));
    m_root = m_view->rootObject();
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

void EditorWorkspaceHost::setTitle(QWidget *widget) { setWidget(Title, widget); }
void EditorWorkspaceHost::setTracks(QWidget *widget) { setWidget(Tracks, widget); }
void EditorWorkspaceHost::setEditor(QWidget *widget) { setWidget(Editor, widget); }
QWidget *EditorWorkspaceHost::editor() const { return m_widgets[Editor]; }

void EditorWorkspaceHost::setWidget(Slot slot, QWidget *widget) {
    if (m_widgets[slot] == widget)
        return;
    if (auto *old = m_widgets[slot].data()) {
        old->hide();
        old->setParent(nullptr);
    }
    m_widgets[slot] = widget;
    if (widget)
        widget->setParent(this);
    if (slot == Tracks)
        m_root->setProperty("hasTracks", widget != nullptr);
    else if (slot == Editor)
        m_root->setProperty("hasEditor", widget != nullptr);
    updateHints();
    if (widget) {
        updatePane(slot);
        widget->show();
    }
    updateGeometry();
}

QWidget *EditorWorkspaceHost::takeEditor() {
    auto *widget = editor();
    setEditor(nullptr);
    return widget;
}

void EditorWorkspaceHost::moveEditorTo(EditorWorkspaceHost &destination) {
    auto *panel = editor();
    if (!panel || &destination == this)
        return;
    Q_ASSERT(!destination.editor());
    auto *sourceWindow = window();
    auto *targetWindow = destination.window();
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
    m_root->setProperty("hasEditor", false);
    updateHints();
    updateGeometry();
    destination.setEditor(panel);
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
        // A collapsed widget may enforce its own minimum size. Moving it out
        // of the workspace also keeps its children out of hit testing.
        if (item->height() <= 0)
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
    m_view->setClearColor(owner->property("transparentWindow").toBool() ? QColor(Qt::transparent)
                                                                      : color);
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
    return QWidget::event(event);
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
    if (watched == window() &&
        (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange ||
         (event->type() == QEvent::DynamicPropertyChange &&
          static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "transparentWindow")))
        updateBackdrop();
    return QWidget::eventFilter(watched, event);
}

void EditorWorkspaceHost::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    m_view->setGeometry(rect());
}
