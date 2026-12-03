#include "ClipEditorView.h"

#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include "Controller/PlaybackController.h"
#include "Controller/TrackController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include "Model/AppStatus/AppStatus.h"
#include "AudioView/AudioView.h"
#include "ParamEditor/ParamEditorGraphicsView.h"
#include "ParamEditor/ParamEditorView.h"
#include "PianoRoll/PhonemeView.h"
#include "PianoRoll/PianoRollView.h"
#include "ToolBar/ClipEditorToolBarView.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/QuickWidgetOrigin.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QLabel>
#include <QEvent>
#include <QQmlComponent>
#include <QQuickItem>
#include <QRectF>
#include <QVBoxLayout>

#include <cmath>

QString ClipEditorView::tabId() const {
    return "ClipEditor";
}

QString ClipEditorView::tabName() const {
    return tr("Edit");
}

AppGlobal::PanelType ClipEditorView::panelType() const {
    return AppGlobal::PanelType::ClipEditor;
}

QWidget *ClipEditorView::toolBar() {
    return m_toolbarView;
}

QWidget *ClipEditorView::content() {
    return this;
}

bool ClipEditorView::isToolBarVisible() const {
    return m_hasActiveClip;
}

ClipEditorView::ClipEditorView(QWidget *parent) : TabPanelPage(parent) {
    setAttribute(Qt::WA_StyledBackground);
    setObjectName("ClipEditorView");

    m_toolbarView = new ClipEditorToolBarView;
    m_toolbarView->setVisible(false);

    m_pianoRollEditorView = new PianoRollEditorView;
    m_pianoRollEditorView->setVisible(false);

    m_audioView = new AudioView;
    m_audioView->setVisible(false);

    // The audio view is a read-only twin of the timeline, so it follows the same
    // playback position the piano roll and the track editor do
    connect(playbackController, &PlaybackController::visualPositionChanged, m_audioView,
            &AudioView::setPlaybackPosition);
    connect(playbackController, &PlaybackController::lastPositionChanged, m_audioView,
            &AudioView::setLastPlaybackPosition);

    m_placeholderLabel = new QLabel(this);
    m_placeholderLabel->setObjectName("clipEditorPlaceholder");
    m_placeholderLabel->setText(tr("Please select a clip to edit"));
    m_placeholderLabel->setAlignment(Qt::AlignCenter);

    const auto mainLayout = new QVBoxLayout;
    mainLayout->addWidget(m_placeholderLabel);
    mainLayout->addWidget(m_pianoRollEditorView);
    mainLayout->addWidget(m_audioView);
    mainLayout->setSpacing(0);
    mainLayout->setContentsMargins({1, 0, 1, 1});
    setLayout(mainLayout);

    connect(m_toolbarView, &ClipEditorToolBarView::editModeChanged,
            m_pianoRollEditorView->pianoRollView(), &PianoRollView::onEditModeChanged);

    connect(appModel, &AppModel::modelChanged, this, &ClipEditorView::onModelChanged);
    connect(appStatus, &AppStatus::activeClipIdChanged, this, &ClipEditorView::onActiveClipChanged);
}

ClipEditorView::~ClipEditorView() {
    disconnect(m_slotDestroyed);
    m_pianoRollEditorView->attachQuickPresentation(nullptr);
    m_audioView->attachQuickPresentation(nullptr);
}

void ClipEditorView::attachQuickToolBar(QQuickItem *slot) {
    m_toolbarView->attachQuickPresentation(slot);
}

void ClipEditorView::attachQuickContent(QQuickItem *slot) {
    if ((!m_quickContent && !slot) || (slot && m_quickSlot == slot))
        return;
    if (!m_quickContent) {
        registerScreenControls();
        auto *graphics = m_pianoRollEditorView->paramEditorView()->graphicsView();
        QQmlComponent component(graphics->engine(), QUrl(QStringLiteral("qrc:/ui/ClipEditorPane.qml")));
        m_quickContent = qobject_cast<QQuickItem *>(component.create());
        if (!m_quickContent)
            qFatal("%s", qPrintable(component.errorString()));
        m_quickContent->setParent(this);
        connect(m_quickContent, &QQuickItem::windowChanged, this, [this] {
            m_quickContent->setProperty("renderOrigin", quickRenderWindowOffset(*m_quickContent));
        });
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                &ClipEditorView::updateQuickPlaceholder);
        m_placeholderLabel->ensurePolished();
        updateQuickPlaceholder();
    }

    disconnect(m_slotDestroyed);
    m_quickSlot = slot;
    if (slot) {
        m_quickContent->setParentItem(slot);
        m_slotDestroyed = connect(slot, &QObject::destroyed, this,
                                  [this] { attachQuickContent(nullptr); });
    }
    refreshPresentation();
    if (!slot)
        m_quickContent->setParentItem(nullptr);
}

void ClipEditorView::refreshPresentation() {
    const bool singing = m_hasActiveClip && m_editorMode == EditorMode::Singing;
    const bool audio = m_hasActiveClip && m_editorMode == EditorMode::Audio;
    auto *slot = m_quickSlot ? m_quickContent->property("editorSlot").value<QQuickItem *>() : nullptr;
    if (m_quickContent)
        m_quickContent->setProperty("hasClip", singing || audio);

    if (singing) {
        m_audioView->attachQuickPresentation(nullptr);
        m_pianoRollEditorView->attachQuickPresentation(slot);
    } else {
        m_pianoRollEditorView->attachQuickPresentation(nullptr);
        m_audioView->attachQuickPresentation(audio ? slot : nullptr);
    }

    m_pianoRollEditorView->setVisible(singing && !slot);
    m_audioView->setVisible(audio && !slot);
    m_placeholderLabel->setVisible(!singing && !audio && !slot);
}

void ClipEditorView::updateQuickPlaceholder() const {
    if (!m_quickContent)
        return;
    const auto *theme = ThemeManager::instance();
    m_quickContent->setProperty("placeholderText", m_placeholderLabel->text());
    m_quickContent->setProperty("placeholderFont", m_placeholderLabel->font());
    m_quickContent->setProperty(
        "placeholderColor", theme->semanticColor(QStringLiteral("control.foreground.disabled")));
}

PianoRollViewState ClipEditorView::viewState() const {
    if (m_editorMode == EditorMode::Audio)
        return m_audioView->viewState();
    auto state = m_pianoRollEditorView->pianoRollView()->viewState();
    state.editMode = m_toolbarView->editMode();
    return state;
}

ParameterEditorViewState ClipEditorView::parameterViewState() const {
    return m_pianoRollEditorView->paramEditorView()->viewState();
}

EditorViewGlobal::Region ClipEditorView::focusedRegion() const {
    // The audio view has no editing surface, so nothing in it can take focus and
    // own an edit command
    if (m_editorMode == EditorMode::Audio)
        return EditorViewGlobal::Region::None;
    if (m_pianoRollEditorView->pianoRollView()->hasEditorFocus())
        return EditorViewGlobal::Region::PianoRoll;
    if (m_pianoRollEditorView->paramEditorView()->hasEditorFocus())
        return EditorViewGlobal::Region::Parameters;
    return EditorViewGlobal::Region::None;
}

bool ClipEditorView::regionVisible(const EditorViewGlobal::Region region) const {
    return m_pianoRollEditorView->regionVisible(region);
}

bool ClipEditorView::hasActiveSingingClip() const {
    return m_hasActiveClip && m_editorMode == EditorMode::Singing;
}

bool ClipEditorView::supportsEditMode(const EditorViewGlobal::PianoRollEditMode mode) const {
    return m_toolbarView->supportsEditMode(mode);
}

bool ClipEditorView::centerAt(const double tick, const double keyIndex) const {
    if (!std::isfinite(tick) || !std::isfinite(keyIndex))
        return false;
    if (m_editorMode == EditorMode::Audio)
        return m_audioView->centerAt(tick);
    return m_pianoRollEditorView->pianoRollView()->centerAt(tick, keyIndex);
}

bool ClipEditorView::setViewScale(const double horizontalScale, const double verticalScale) const {
    const auto previousState = viewState();
    if (m_editorMode == EditorMode::Audio) {
        // No vertical axis to scale, and the pitch half of the state is a
        // constant, so only the time viewport moves
        return m_audioView->setTimeViewport(previousState.centerTick, horizontalScale);
    }
    if (!m_pianoRollEditorView->pianoRollView()->setViewScale(horizontalScale, verticalScale))
        return false;
    return centerAt(previousState.centerTick, previousState.centerKeyIndex);
}

bool ClipEditorView::setTimeViewport(const double centerTick, const double horizontalScale) const {
    if (m_editorMode == EditorMode::Audio)
        return m_audioView->setTimeViewport(centerTick, horizontalScale);
    return m_pianoRollEditorView->pianoRollView()->setTimeViewport(centerTick, horizontalScale);
}

bool ClipEditorView::setPitchViewport(const double centerKeyIndex,
                                      const double verticalScale) const {
    if (m_editorMode == EditorMode::Audio)
        return false;
    return m_pianoRollEditorView->pianoRollView()->setPitchViewport(centerKeyIndex, verticalScale);
}

bool ClipEditorView::setEditMode(const EditorViewGlobal::PianoRollEditMode mode) {
    return m_toolbarView->setEditMode(mode);
}

bool ClipEditorView::setRegionVisibility(const bool pianoRollVisible,
                                         const bool parametersVisible) const {
    if (m_editorMode == EditorMode::Audio)
        return false;
    return m_pianoRollEditorView->setRegionVisibility(pianoRollVisible, parametersVisible);
}

bool ClipEditorView::showRegion(const EditorViewGlobal::Region region) const {
    return hasActiveSingingClip() && m_pianoRollEditorView->showRegion(region);
}

bool ClipEditorView::focusRegion(const EditorViewGlobal::Region region) const {
    return hasActiveSingingClip() && m_pianoRollEditorView->focusRegion(region);
}

bool ClipEditorView::setParameterForeground(const ParamInfo::Name name) const {
    return hasActiveSingingClip() &&
           m_pianoRollEditorView->paramEditorView()->setForegroundParameter(name);
}

bool ClipEditorView::setParameterBackground(const ParamInfo::Name name) const {
    return hasActiveSingingClip() &&
           m_pianoRollEditorView->paramEditorView()->setBackgroundParameter(name);
}

bool ClipEditorView::swapParameters() const {
    return hasActiveSingingClip() && m_pianoRollEditorView->paramEditorView()->swapParameters();
}

bool ClipEditorView::setParameterEditMode(const EditorViewGlobal::ParameterEditMode mode) const {
    return hasActiveSingingClip() &&
           m_pianoRollEditorView->paramEditorView()->setParameterEditMode(mode);
}

bool ClipEditorView::setParameterValueViewport(const double centerRatio,
                                               const double verticalScale) const {
    return hasActiveSingingClip() &&
           m_pianoRollEditorView->paramEditorView()->setValueViewport(centerRatio, verticalScale);
}

HistoryFocusVisibility ClipEditorView::focusVisibility(const HistoryFocus &focus) const {
    return m_pianoRollEditorView->pianoRollView()->focusVisibility(focus);
}

bool ClipEditorView::revealFocus(const HistoryFocus &focus) const {
    return revealFocus(focus, true);
}

bool ClipEditorView::revealFocus(const HistoryFocus &focus, const bool animated) const {
    return m_pianoRollEditorView->pianoRollView()->revealFocus(focus, animated);
}

void ClipEditorView::refreshTrackPresentation() {
    Track *trackRef = nullptr;
    appModel->findClipById(appStatus->activeClipId, trackRef);
    if (m_presentationTrack == trackRef)
        return;

    disconnect(m_trackColorConnection);
    m_presentationTrack = trackRef;
    if (!trackRef)
        return;
    applyTrackColor(trackRef->colorIndex());
    m_trackColorConnection = connect(trackRef, &Track::propertyChanged, this,
                                     [this, trackRef] { applyTrackColor(trackRef->colorIndex()); });
}

void ClipEditorView::previewActiveClipTrackColor(const int colorIndex) const {
    applyTrackColor(colorIndex);
}

void ClipEditorView::onModelChanged() {
    m_toolbarView->setDataContext(nullptr);
    reset();
}

void ClipEditorView::onActiveClipChanged(const int clipId) {
    Track *trackRef = nullptr;
    const auto clip = appModel->findClipById(clipId, trackRef);
    m_toolbarView->setDataContext(clip);
    clipController->setClip(clip);

    disconnect(m_clipPropertyConnection);
    refreshTrackPresentation();
    if (clip)
        m_clipPropertyConnection =
            connect(clip, &Clip::propertyChanged, this, &ClipEditorView::refreshTrackPresentation);

    bool hadActiveClip = m_hasActiveClip;
    if (clip == nullptr) {
        moveToNullClipState();
    } else if (clip->clipType() == Clip::Singing) {
        moveToSingingClipState(dynamic_cast<SingingClip *>(clip));
    } else if (clip->clipType() == Clip::Audio) {
        moveToAudioClipState(dynamic_cast<AudioClip *>(clip));
    }
    refreshPresentation();

    if (hadActiveClip != m_hasActiveClip) {
        emit toolBarVisibilityChanged();
    }
}

void ClipEditorView::moveToSingingClipState(SingingClip *clip) {
    m_editorMode = EditorMode::Singing;
    m_hasActiveClip = true;
    editorViewController->setClipEditorReadOnly(false);
    m_audioView->setDataContext(nullptr);
    m_pianoRollEditorView->setDataContext(clip);
    m_pianoRollEditorView->pianoRollView()->onEditModeChanged(m_toolbarView->editMode());
}

void ClipEditorView::moveToAudioClipState(AudioClip *clip) {
    m_editorMode = EditorMode::Audio;
    m_hasActiveClip = clip != nullptr;
    m_pianoRollEditorView->setDataContext(nullptr);
    resetPianoRollViewportRange();
    // Nothing in the audio view can be edited, so the page has no edit target at
    // all, and re-activating it later must not bring the hidden piano roll back
    editorViewController->setClipEditorReadOnly(true);
    m_audioView->setDataContext(clip);
    // Position is only pushed on change, so a view that appears while playback is
    // stopped would otherwise draw the indicator wherever the last tick left it
    m_audioView->setPlaybackPosition(playbackController->position());
    m_audioView->setLastPlaybackPosition(playbackController->lastPosition());
}

void ClipEditorView::moveToNullClipState() {
    m_editorMode = EditorMode::None;
    m_hasActiveClip = false;
    // No clip is shown, so the page has nothing to edit either
    editorViewController->setClipEditorReadOnly(true);
    m_audioView->setDataContext(nullptr);
    resetPianoRollViewportRange();
    m_pianoRollEditorView->setDataContext(nullptr);
}

void ClipEditorView::resetPianoRollViewportRange() const {
    appStatus->pianoRollVisibleRect = QRectF(); // null rect → invalid
}

void ClipEditorView::reset() {
    onActiveClipChanged(-1);
}

void ClipEditorView::resetDocumentScopedViewState() {
    m_pianoRollEditorView->pianoRollView()->setViewScale(1.0, 1.0);
    m_pianoRollEditorView->paramEditorView()->resetDocumentScopedToolState();
    // The toolbar owns the edit mode and propagates it to the piano roll
    setEditMode(EditorViewGlobal::PianoRollEditMode::Select);
}

void ClipEditorView::applyTrackColor(const int colorIndex) const {
    m_pianoRollEditorView->pianoRollView()->setTrackColorIndex(colorIndex);
    m_pianoRollEditorView->pianoRollView()->update();
    m_pianoRollEditorView->paramEditorView()->setTrackColorIndex(colorIndex);
    // The audio view colours its waveforms from the same track palette
    m_audioView->setTrackColorIndex(colorIndex);
}

void ClipEditorView::changeEvent(QEvent *event) {
    TabPanelPage::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        m_placeholderLabel->setText(tr("Please select a clip to edit"));
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange)
        updateQuickPlaceholder();
}
