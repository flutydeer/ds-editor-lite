#include "EditorViewController.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "ClipController.h"
#include "Interface/IEditorView.h"
#include "Interface/IPanel.h"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>

#include <algorithm>
#include <utility>

namespace {
    const Automation::WindowId *guiWindowId(const Automation::CoreRuntime *runtime) {
        if (!runtime || !runtime->windowId())
            return nullptr;
        return &*runtime->windowId();
    }

    std::optional<Automation::EditorRevealDto> revealDto(const HistoryFocus &focus) {
        Automation::EditorRevealKind kind;
        if (focus.kind == HistoryFocusKind::TrackClips)
            kind = Automation::EditorRevealKind::TrackClips;
        else if (focus.kind == HistoryFocusKind::PianoRollNotes)
            kind = Automation::EditorRevealKind::PianoRollNotes;
        else
            return std::nullopt;
        return Automation::EditorRevealDto{
            .kind = kind,
            .objectIds = focus.objectIds,
            .containerId = focus.containerId,
            .trackId = focus.trackId,
            .trackIndex = focus.trackIndex,
            .tickStart = focus.tickStart,
            .tickEnd = focus.tickEnd,
            .valueStart = focus.valueStart,
            .valueEnd = focus.valueEnd,
            .ticksAreLocal = focus.ticksAreLocal,
            .allowRangeFallback = true,
            .fallbackSpans = focus.fallbackSpans,
            .revealMode = focus.revealMode,
        };
    }
}

EditorViewController::EditorViewController(QObject *parent) : QObject(parent) {
    if (qApp)
        qApp->installEventFilter(this);
    connect(clipController, &ClipController::hasSelectedNotesChanged, this, [this] {
        if (m_activeEditTarget == EditorInteraction::Target::PianoRoll)
            emit editCommandCapabilitiesChanged();
    });
}

EditorViewController::~EditorViewController() {
    if (qApp)
        qApp->removeEventFilter(this);
}

LITE_SINGLETON_IMPLEMENT_INSTANCE(EditorViewController)

void EditorViewController::setView(IEditorView *view) {
    m_view = view;
}

std::optional<EditorViewState> EditorViewController::captureState() const {
    if (!m_view)
        return std::nullopt;
    return m_view->captureEditorViewState();
}

bool EditorViewController::restoreState(const EditorViewState &state) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().restoreView(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui}, state);
}

bool EditorViewController::centerTrackPanelAt(double tick, double trackIndex) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().centerTrackPanel(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui}, tick,
               trackIndex);
}

bool EditorViewController::setTrackPanelScale(double horizontalScale, double verticalScale) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setTrackPanelScale(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               horizontalScale, verticalScale);
}

bool EditorViewController::setPanelVisibility(bool trackPanelVisible,
                                              bool bottomPanelVisible) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setPanelVisibility(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               trackPanelVisible, bottomPanelVisible);
}

bool EditorViewController::showBottomPanelPage(const QString &pageId) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().showBottomPanelPage(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui}, pageId);
}

bool EditorViewController::centerPianoRollAt(double tick, double keyIndex) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().centerPianoRoll(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui}, tick,
               keyIndex);
}

bool EditorViewController::setPianoRollScale(double horizontalScale, double verticalScale) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setPianoRollScale(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               horizontalScale, verticalScale);
}

bool EditorViewController::setPianoRollEditMode(EditorViewGlobal::PianoRollEditMode mode) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setPianoRollEditMode(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui}, mode);
}

bool EditorViewController::setPianoRollQuantize(const int quantize, const bool enabled) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setPianoRollQuantize(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               quantize, enabled);
}

bool EditorViewController::setTrackAutoPageTurn(const bool enabled) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setAutoPageTurn(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               Automation::EditorAutoPageTarget::TrackPanel, enabled);
}

bool EditorViewController::setPianoRollAutoPageTurn(const bool enabled) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto *windowId = guiWindowId(runtime);
    return windowId &&
           runtime->facade().setAutoPageTurn(
               {.windowId = *windowId, .source = Automation::InvocationSource::TrustedGui},
               Automation::EditorAutoPageTarget::PianoRoll, enabled);
}

void EditorViewController::resetDocumentScopedState() {
    if (!m_view)
        return;
    m_view->resetDocumentScopedViewState();
    syncPianoRollEditMode(EditorViewGlobal::PianoRollEditMode::Select);
}

bool EditorViewController::applyRestoreState(const EditorViewState &state) const {
    return m_view && m_view->restoreEditorViewState(state);
}

bool EditorViewController::applyCenterTrackPanelAt(const double tick,
                                                   const double trackIndex) const {
    return m_view && m_view->centerTrackPanelAt(tick, trackIndex);
}

bool EditorViewController::applyTrackPanelScale(const double horizontalScale,
                                                const double verticalScale) const {
    return m_view && m_view->setTrackPanelScale(horizontalScale, verticalScale);
}

bool EditorViewController::applyTrackPanelViewport(const TrackPanelViewState &state) const {
    return m_view && m_view->setTrackPanelViewport(state);
}

bool EditorViewController::applyPanelVisibility(const bool trackPanelVisible,
                                                const bool bottomPanelVisible) const {
    return m_view && m_view->setEditorPanelVisibility(trackPanelVisible, bottomPanelVisible);
}

bool EditorViewController::applyBottomPanelPage(const QString &pageId) const {
    return m_view && m_view->showBottomPanelPage(pageId);
}

bool EditorViewController::applyShowRegion(const EditorViewGlobal::Region region) const {
    return m_view && m_view->showEditorRegion(region);
}

bool EditorViewController::applyFocusRegion(const EditorViewGlobal::Region region) const {
    return m_view && m_view->focusEditorRegion(region);
}

bool EditorViewController::applyCenterPianoRollAt(const double tick, const double keyIndex) const {
    return m_view && m_view->centerPianoRollAt(tick, keyIndex);
}

bool EditorViewController::applyPianoRollScale(const double horizontalScale,
                                               const double verticalScale) const {
    return m_view && m_view->setPianoRollScale(horizontalScale, verticalScale);
}

bool EditorViewController::applyClipEditorTimeViewport(const double centerTick,
                                                       const double horizontalScale) const {
    return m_view && m_view->setClipEditorTimeViewport(centerTick, horizontalScale);
}

bool EditorViewController::applyPianoRollPitchViewport(const double centerKeyIndex,
                                                       const double verticalScale) const {
    return m_view && m_view->setPianoRollPitchViewport(centerKeyIndex, verticalScale);
}

bool EditorViewController::applyPianoRollEditMode(
    const EditorViewGlobal::PianoRollEditMode mode) const {
    return m_view && m_view->setPianoRollEditMode(mode);
}

bool EditorViewController::applyParameterForeground(const ParamInfo::Name name) const {
    return m_view && m_view->setParameterForeground(name);
}

bool EditorViewController::applyParameterBackground(const ParamInfo::Name name) const {
    return m_view && m_view->setParameterBackground(name);
}

bool EditorViewController::applySwapParameters() const {
    return m_view && m_view->swapParameters();
}

bool EditorViewController::applyParameterEditMode(
    const EditorViewGlobal::ParameterEditMode mode) const {
    return m_view && m_view->setParameterEditMode(mode);
}

bool EditorViewController::applyParameterValueViewport(const double centerRatio,
                                                       const double verticalScale) const {
    return m_view && m_view->setParameterValueViewport(centerRatio, verticalScale);
}

void EditorViewController::previewActiveClipTrackColor(int colorIndex) const {
    if (m_view)
        m_view->previewActiveClipTrackColor(colorIndex);
}

HistoryFocusVisibility EditorViewController::focusVisibility(const HistoryFocus &focus) const {
    return m_view ? m_view->focusVisibility(focus) : HistoryFocusVisibility::Unavailable;
}

bool EditorViewController::revealFocus(const HistoryFocus &focus) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto target = revealDto(focus);
    const auto *windowId = guiWindowId(runtime);
    if (!windowId || !target)
        return false;
    const auto version = runtime->documentVersion();
    return static_cast<bool>(
        runtime->facade().reveal({.documentId = version.documentId,
                                  .expectedRevision = version.revision,
                                  .windowId = *windowId,
                                  .source = Automation::InvocationSource::TrustedGui},
                                 *target, false));
}

bool EditorViewController::finalizeFocus(const HistoryFocus &focus) const {
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    const auto target = revealDto(focus);
    const auto *windowId = guiWindowId(runtime);
    if (!windowId || !target)
        return false;
    const auto version = runtime->documentVersion();
    return static_cast<bool>(
        runtime->facade().reveal({.documentId = version.documentId,
                                  .expectedRevision = version.revision,
                                  .windowId = *windowId,
                                  .source = Automation::InvocationSource::TrustedGui},
                                 *target, true));
}

bool EditorViewController::applyRevealFocus(const HistoryFocus &focus, const bool finalize) const {
    return m_view && (finalize ? m_view->finalizeFocus(focus) : m_view->revealFocus(focus));
}

void EditorViewController::clearFocusPreview() const {
    if (m_view)
        m_view->clearFocusPreview();
}

void EditorViewController::registerPanel(IPanel *panel) {
    if (!panel || m_panels.contains(panel))
        return;
    m_panels.append(panel);
    panel->setPanelActive(panel->panelType() == m_activePanel);
}

void EditorViewController::unregisterPanel(IPanel *panel) {
    m_panels.removeAll(panel);
    m_panelWindows.erase(std::remove_if(m_panelWindows.begin(), m_panelWindows.end(),
                                        [panel](const PanelWindowBinding &binding) {
                                            return binding.panel == panel;
                                        }),
                         m_panelWindows.end());
}

void EditorViewController::setPanelWindow(IPanel *panel, QWindow *window) {
    if (!panel || !window)
        return;
    for (auto &binding : m_panelWindows) {
        if (binding.panel == panel) {
            binding.window = window;
            return;
        }
    }
    m_panelWindows.append({window, panel});
}

void EditorViewController::clearPanelWindows() {
    m_panelWindows.clear();
}

bool EditorViewController::hasSeparatedPanelWindows() const {
    QWindow *firstWindow = nullptr;
    for (const auto &binding : std::as_const(m_panelWindows)) {
        auto *window = binding.window.data();
        if (!window)
            continue;
        if (!firstWindow)
            firstWindow = window;
        else if (window != firstWindow)
            return true;
    }
    return false;
}

std::optional<AppGlobal::PanelType> EditorViewController::panelTypeForWindow(
    const QWindow *window) const {
    if (!window)
        return std::nullopt;
    bool hostsPanel = false;
    for (const auto &binding : std::as_const(m_panelWindows)) {
        if (binding.window.data() != window)
            continue;
        hostsPanel = true;
        // A window can host several pages; only a visible one can claim focus.
        if (const auto *panel = binding.panel; panel && panel->panelVisible())
            return panel->panelType();
    }
    return hostsPanel ? std::optional<AppGlobal::PanelType>(AppGlobal::Generic) : std::nullopt;
}

void EditorViewController::activateWindowPanel(QWindow *window) {
    if (!hasSeparatedPanelWindows())
        return;
    const auto type = panelTypeForWindow(window);
    if (!type)
        return;
    const auto target = *type == AppGlobal::ClipEditor
                            ? m_lastClipEditTarget
                            : EditorInteraction::defaultTargetForPanel(*type);
    // Bypass the active-window clamp in setActiveContext(): this call *is* the
    // activation, and QApplication::activeWindow() may still name the old window.
    applyActiveContext(*type, target);
}

void EditorViewController::bringPanelWindowToFront(const AppGlobal::PanelType panel) {
    for (const auto &binding : std::as_const(m_panelWindows)) {
        if (!binding.panel || binding.panel->panelType() != panel)
            continue;
        auto *window = binding.window.data();
        if (!window)
            return;
        if (window->windowStates().testFlag(Qt::WindowMinimized))
            window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized);
        window->raise();
        window->requestActivate();
        return;
    }
}

void EditorViewController::setActivePanel(AppGlobal::PanelType panel) {
    setActiveContext(panel, EditorInteraction::defaultTargetForPanel(panel));
}

void EditorViewController::setActiveRegion(const EditorViewGlobal::Region region) {
    switch (region) {
        case EditorViewGlobal::Region::TrackPanel:
            setActiveContext(AppGlobal::TracksEditor, EditorInteraction::Target::Tracks);
            break;
        case EditorViewGlobal::Region::PianoRoll:
            setActiveContext(AppGlobal::ClipEditor, EditorInteraction::Target::PianoRoll);
            break;
        case EditorViewGlobal::Region::Parameters:
            setActiveContext(AppGlobal::ClipEditor, EditorInteraction::Target::Parameters);
            break;
        case EditorViewGlobal::Region::None:
            setActiveContext(AppGlobal::Generic, EditorInteraction::Target::None);
            break;
    }
}

void EditorViewController::activatePanelContext(const AppGlobal::PanelType panel) {
    const auto target = panel == AppGlobal::ClipEditor
                            ? m_lastClipEditTarget
                            : EditorInteraction::defaultTargetForPanel(panel);
    setActiveContext(panel, target);
}

void EditorViewController::syncPanelVisibility(const bool trackPanelVisible,
                                               const bool bottomPanelVisible,
                                               const AppGlobal::PanelType bottomPanelType) {
    if (!trackPanelVisible && !bottomPanelVisible)
        return;
    if (!bottomPanelVisible) {
        setActivePanel(AppGlobal::TracksEditor);
        return;
    }
    if (!trackPanelVisible && m_activePanel != bottomPanelType)
        activatePanelContext(bottomPanelType);
}

void EditorViewController::syncEditTargetVisibility(const EditorInteraction::Target target,
                                                    const bool visible,
                                                    const AppGlobal::PanelType fallbackPanel) {
    if (!visible && m_activeEditTarget == target)
        setActivePanel(fallbackPanel);
}

AppGlobal::PanelType EditorViewController::activePanel() const {
    return m_activePanel;
}

EditorViewGlobal::Region EditorViewController::activeRegion() const {
    switch (m_activeEditTarget) {
        case EditorInteraction::Target::Tracks:
            return EditorViewGlobal::Region::TrackPanel;
        case EditorInteraction::Target::PianoRoll:
            return EditorViewGlobal::Region::PianoRoll;
        case EditorInteraction::Target::Parameters:
            return EditorViewGlobal::Region::Parameters;
        case EditorInteraction::Target::None:
            return EditorViewGlobal::Region::None;
    }
    return EditorViewGlobal::Region::None;
}

void EditorViewController::registerInteractionArea(QObject *area, const AppGlobal::PanelType panel,
                                                   const EditorInteraction::Target target) {
    if (!area)
        return;
    updateInteractionArea(area, panel, target);
}

void EditorViewController::updateInteractionArea(QObject *area, const AppGlobal::PanelType panel,
                                                 const EditorInteraction::Target target) {
    if (!area)
        return;
    m_interactionAreas.erase(
        std::remove_if(m_interactionAreas.begin(), m_interactionAreas.end(),
                       [](const InteractionArea &entry) { return entry.object.isNull(); }),
        m_interactionAreas.end());
    for (auto &entry : m_interactionAreas) {
        if (entry.object == area) {
            entry.panel = panel;
            entry.target = target;
            return;
        }
    }
    m_interactionAreas.append({area, panel, target});
}

void EditorViewController::unregisterInteractionArea(QObject *area) {
    m_interactionAreas.erase(std::remove_if(m_interactionAreas.begin(), m_interactionAreas.end(),
                                            [area](const InteractionArea &entry) {
                                                return entry.object.isNull() ||
                                                       entry.object == area;
                                            }),
                             m_interactionAreas.end());
}

EditorInteraction::Target EditorViewController::activeEditTarget() const {
    return m_activeEditTarget;
}

void EditorViewController::setClipEditorReadOnly(const bool readOnly) {
    if (m_clipEditorReadOnly == readOnly)
        return;
    m_clipEditorReadOnly = readOnly;
    // The remembered target names a surface that is about to disappear, and the
    // target in force right now may already be routed to it. Both have to go,
    // whatever panel happened to be active when the clip changed
    m_lastClipEditTarget = readOnly
                               ? EditorInteraction::Target::None
                               : EditorInteraction::defaultTargetForPanel(AppGlobal::ClipEditor);
    if (readOnly && m_activePanel == AppGlobal::ClipEditor)
        setActiveEditTarget(EditorInteraction::Target::None);
}

void EditorViewController::syncPianoRollEditMode(const EditorViewGlobal::PianoRollEditMode mode) {
    if (m_pianoRollEditMode == mode)
        return;
    m_pianoRollEditMode = mode;
    emit editCommandCapabilitiesChanged();
}

void EditorViewController::activateEditTarget(const EditorInteraction::Target target) {
    AppGlobal::PanelType panel = AppGlobal::Generic;
    switch (target) {
        case EditorInteraction::Target::Tracks:
            panel = AppGlobal::TracksEditor;
            break;
        case EditorInteraction::Target::PianoRoll:
        case EditorInteraction::Target::Parameters:
            panel = AppGlobal::ClipEditor;
            break;
        case EditorInteraction::Target::None:
            return;
    }
    setActiveContext(panel, target);
}

bool EditorViewController::supportsEditCommand(const EditorInteraction::Command command) const {
    return supportsEditCommand(command, m_activeEditTarget);
}

bool EditorViewController::supportsEditCommand(const EditorInteraction::Command command,
                                              const EditorInteraction::Target target) const {
    const auto supported =
        target == EditorInteraction::Target::PianoRoll
            ? EditorInteraction::supportsCommand(target, command, m_pianoRollEditMode)
            : EditorInteraction::supportsCommand(target, command);
    if (!supported)
        return false;
    if (command == EditorInteraction::Command::FillLyrics)
        return clipController->hasSelectedNotes();
    return true;
}

void EditorViewController::requestEditCommand(const EditorInteraction::Command command,
                                              QWindow *ownerWindow) {
    requestEditCommand(command, m_activeEditTarget, ownerWindow);
}

void EditorViewController::requestEditCommand(const EditorInteraction::Command command,
                                              const EditorInteraction::Target target,
                                              QWindow *ownerWindow) {
    if (!supportsEditCommand(command, target))
        return;
    switch (command) {
        case EditorInteraction::Command::FillLyrics:
            clipController->onFillLyric(ownerWindow);
            return;
        case EditorInteraction::Command::SearchLyrics:
            clipController->onSearchLyric(ownerWindow);
            return;
        default:
            emit editCommandRequested(target, command);
            return;
    }
}

bool EditorViewController::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::WindowActivate) {
        if (auto *window = qobject_cast<QWindow *>(watched))
            activateWindowPanel(window);
        return QObject::eventFilter(watched, event);
    }
    if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::FocusIn)
        return QObject::eventFilter(watched, event);

    for (auto *object = watched; object; object = object->parent()) {
        for (const auto &entry : std::as_const(m_interactionAreas)) {
            if (entry.object == object) {
                setActiveContext(entry.panel, entry.target);
                return QObject::eventFilter(watched, event);
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void EditorViewController::setActiveContext(AppGlobal::PanelType panel,
                                            EditorInteraction::Target target) {
    // In detached mode window activation owns the active panel. A page switch,
    // a visibility sync or a click in the other window must not steal it. The
    // edit target has to follow the clamped panel, otherwise it would name a
    // surface belonging to a window that is not active.
    if (hasSeparatedPanelWindows()) {
        if (const auto owner = panelTypeForWindow(QGuiApplication::focusWindow());
            owner && *owner != panel) {
            panel = *owner;
            target = panel == AppGlobal::ClipEditor
                         ? m_lastClipEditTarget
                         : EditorInteraction::defaultTargetForPanel(panel);
        }
    }
    applyActiveContext(panel, target);
}

void EditorViewController::applyActiveContext(const AppGlobal::PanelType panel,
                                             const EditorInteraction::Target target) {
    auto effectiveTarget = target;
    if (panel == AppGlobal::ClipEditor) {
        if (m_clipEditorReadOnly) {
            // Nothing on a read-only clip editor page can be edited, and a request
            // that still names the piano roll or the parameter editor must not
            // revive a surface that is not on screen
            effectiveTarget = EditorInteraction::Target::None;
        } else if (target == EditorInteraction::Target::PianoRoll ||
                   target == EditorInteraction::Target::Parameters) {
            m_lastClipEditTarget = target;
        }
    }
    if (m_activePanel != panel) {
        m_activePanel = panel;
        for (const auto registeredPanel : std::as_const(m_panels))
            registeredPanel->setPanelActive(registeredPanel->panelType() == panel);
        emit activePanelChanged(panel);
    }
    setActiveEditTarget(effectiveTarget);
}

void EditorViewController::setActiveEditTarget(const EditorInteraction::Target target) {
    if (m_activeEditTarget == target)
        return;
    m_activeEditTarget = target;
    emit activeEditTargetChanged(target);
}
