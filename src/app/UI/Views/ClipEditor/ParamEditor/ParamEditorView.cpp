#include "ParamEditorView.h"

#include "ParamEditorCanvas.h"
#include "ParamEditorInfoArea.h"
#include "ParamEditorToolBarView.h"
#include "SpeakerMixEditorView.h"
#include "ParameterControlPalette.h"
#include "../QuickSlotLayout.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "Utils/UiLanguageManager.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/EditorViewController.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include "Model/AppOptions/AppOptions.h"
#include "Controller/PlaybackController.h"
#include "Model/Utils/ParamUtils.h"
#include "UI/Dialogs/Base/MessageDialog.h"

#include <QEvent>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>

using namespace SpeakerMixModel;

namespace {
    Automation::CommandContext commandContext(const Automation::CoreRuntime &runtime) {
        return {.expected = runtime.documentVersion(),
                .source = Automation::InvocationSource::TrustedGui};
    }
}

ParamEditorView::ParamEditorView(QObject *parent) : QObject(parent) {
    const auto option = appOptions->general();
    const auto foregroundParam = option->defaultForegroundParam;
    const auto backgroundParam = option->defaultBackgroundParam;
    m_foregroundParam = foregroundParam;
    m_backgroundParam = backgroundParam;
    const auto foregroundProperties = paramUtils->getPropertiesByName(foregroundParam);
    const auto backgroundProperties = paramUtils->getPropertiesByName(backgroundParam);

    m_infoArea = new ParamEditorInfoArea(this);
    m_infoArea->setParamProperties(*foregroundProperties);

    m_canvas = new ParamEditorCanvas(*foregroundProperties, *backgroundProperties);
    m_canvas->setParent(this);
    m_toolBar = new ParamEditorToolBarView(this);

    auto &engine = sharedEditorQmlEngine();
    QQmlComponent pane(&engine, QUrl(QStringLiteral("qrc:/ui/ParameterEditorPane.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(pane.createWithInitialProperties(
        {{"axisWidth", ClipEditorGlobal::pianoKeyboardWidth},
         {"toolbarHeight", ClipEditorGlobal::paramEditorToolBarHeight}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(pane.errorString()));
    m_quickContent->setParent(this);
    const auto slot = [this](const char *name) {
        return m_quickContent->property(name).value<QQuickItem *>();
    };
    m_infoArea->attachQuickPresentation(slot("axisSlot"));
    fillQuickSlot(*m_canvas, *slot("canvasSlot"));
    m_toolBar->attachQuickPresentation(slot("toolbarSlot"));
    editorViewController->registerInteractionArea(m_quickContent, AppGlobal::ClipEditor,
                                                  EditorInteraction::Target::Parameters);
    const auto syncVisibility = [this] {
        editorViewController->syncEditTargetVisibility(
            EditorInteraction::Target::Parameters,
            m_quickContent->window() && m_quickContent->isVisible() && m_quickContent->height() > 0,
            AppGlobal::ClipEditor);
    };
    connect(m_quickContent, &QQuickItem::visibleChanged, this, syncVisibility);
    connect(m_quickContent, &QQuickItem::heightChanged, this, syncVisibility);
    connect(m_quickContent, SIGNAL(windowOriginChanged()), this, SLOT(syncQuickOrigins()));
    connect(m_quickContent, SIGNAL(rasterScaleChanged()), this, SLOT(syncQuickOrigins()));
    connect(m_quickContent, &QQuickItem::windowChanged, this, [this, syncVisibility] {
        syncQuickOrigins();
        syncVisibility();
    });

    connect(m_canvas->speakerMixView(), &SpeakerMixEditorView::speakerColorsChanged, this,
            &ParamEditorView::refreshSpeakerMixToolBar);
    // Refresh the speaker mix toolbar after the LanguageChange event so the
    // editor view has already rebuilt its display names for the new language.
    if (const auto *langMgr = UiLanguageManager::instance()) {
        connect(langMgr, &UiLanguageManager::languageChanged, this,
                &ParamEditorView::refreshSpeakerMixToolBar);
    }

    QQmlComponent notice(&engine, QUrl(QStringLiteral("qrc:/ui/ParameterEmptyState.qml")));
    auto *canvas = m_canvas;
    m_emptyState = qobject_cast<QQuickItem *>(notice.createWithInitialProperties(
        {{"parent", QVariant::fromValue<QQuickItem *>(canvas)},
         {"controlFont", QGuiApplication::font()},
         {"colors", parameterControlPalette()}}));
    if (m_emptyState) {
        m_emptyState->setParent(canvas);
        connect(m_emptyState, SIGNAL(actionRequested()), this, SLOT(onEmptyStateAction()));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, m_emptyState,
                [this] { m_emptyState->setProperty("colors", parameterControlPalette()); });
    } else {
        qWarning() << notice.errors();
    }

    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this, [this] {
        const auto font = QGuiApplication::font();
        if (m_emptyState)
            m_emptyState->setProperty("controlFont", font);
        m_canvas->setCanvasFont(font);
    });
    connect(&engine, &EditorQmlEngine::languageChanged, this,
            &ParamEditorView::refreshParameterSupportState);
    connect(m_toolBar, &ParamEditorToolBarView::foregroundChanged, this,
            &ParamEditorView::onForegroundChanged);
    connect(m_toolBar, &ParamEditorToolBarView::backgroundChanged, this,
            &ParamEditorView::onBackgroundChanged);
    connect(m_toolBar, &ParamEditorToolBarView::editModeChanged, m_canvas,
            &ParamEditorCanvas::setEditMode);
    connect(m_toolBar, &ParamEditorToolBarView::previousKeyframe, this,
            &ParamEditorView::onPreviousKeyframe);
    connect(m_toolBar, &ParamEditorToolBarView::nextKeyframe, this,
            &ParamEditorView::onNextKeyframe);
    connect(m_toolBar, &ParamEditorToolBarView::bypassDynamicMix, this,
            &ParamEditorView::onBypassDynamicMix);
    connect(m_toolBar, &ParamEditorToolBarView::resumeDynamicMix, this,
            &ParamEditorView::onResumeDynamicMix);
    connect(m_toolBar, &ParamEditorToolBarView::stopDynamicMix, this,
            &ParamEditorView::onStopDynamicMix);
    connect(
        editorViewController, &EditorViewController::editCommandRequested, this,
        [this](const EditorInteraction::Target target, const EditorInteraction::Command command) {
            if (target == EditorInteraction::Target::Parameters)
                executeEditCommand(command);
        });

    auto *mixView = m_canvas->speakerMixView();
    connect(mixView, &SpeakerMixEditorView::speakerMixEdited, this,
            &ParamEditorView::onSpeakerMixEdited);
    connect(appModel, &AppModel::modelChanged, this, [this] {
        m_unsupportedParameterPromptState.resetForProject();
        hideEmptyState();
    });
}

ParamEditorView::~ParamEditorView() {
    editorViewController->unregisterInteractionArea(m_quickContent);
    disconnect(m_quickContent, nullptr, this, nullptr);
    delete m_quickContent;
}

void ParamEditorView::attachQuickPresentation(QQuickItem *slot) {
    m_quickContent->setParentItem(slot);
}

void ParamEditorView::syncQuickOrigins() {
    if (!m_quickContent->window())
        return;
    m_canvas->setWindowOrigin(quickItemWindowOrigin(*m_canvas));
    m_infoArea->syncQuickOrigin();
}

void ParamEditorView::executeEditCommand(const EditorInteraction::Command command) const {
    if (command == EditorInteraction::Command::DeleteSelection)
        m_canvas->deleteSelection();
}

void ParamEditorView::setDataContext(SingingClip *clip) {
    if (m_clip != clip && m_stopDynamicMixDialog)
        m_stopDynamicMixDialog->reject();
    if (m_clip)
        disconnect(m_clip, &SingingClip::voiceContextChanged, this, nullptr);
    m_clip = clip;
    m_canvas->setDataContext(clip);
    if (m_clip) {
        connect(m_clip, &SingingClip::voiceContextChanged, this,
                [this](const VoiceContextChange &) {
                    refreshSpeakerMixToolBar();
                    refreshParameterSupportState();
                });
    }
    refreshSpeakerMixToolBar();
    refreshParameterSupportState();
}

ParamEditorCanvas *ParamEditorView::canvasItem() const {
    return m_canvas;
}

void ParamEditorView::setTrackColorIndex(int index) {
    m_canvas->setTrackColorIndex(index);
}

ParameterEditorViewState ParamEditorView::viewState() const {
    const auto viewport = m_canvas->normalizedValueViewport();
    const auto span = viewport.second - viewport.first;
    return {
        .foreground = m_foregroundParam,
        .background = m_backgroundParam,
        .editMode = m_toolBar->editMode(),
        .centerRatio = (viewport.first + viewport.second) * 0.5,
        .verticalScale = span > 0.0 ? 1.0 / span : 1.0,
    };
}

bool ParamEditorView::hasDataContext() const {
    return m_clip != nullptr;
}

bool ParamEditorView::setForegroundParameter(const ParamInfo::Name name) {
    return m_toolBar->setForeground(name);
}

bool ParamEditorView::setBackgroundParameter(const ParamInfo::Name name) {
    return m_toolBar->setBackground(name);
}

bool ParamEditorView::swapParameters() {
    return m_toolBar->swapParameters();
}

bool ParamEditorView::setParameterEditMode(const EditorViewGlobal::ParameterEditMode mode) {
    if (m_foregroundParam == ParamInfo::SpeakerMix || !m_toolBar->supportsEditMode(mode))
        return false;
    return m_toolBar->setEditMode(mode);
}

bool ParamEditorView::setValueViewport(const double centerRatio, const double verticalScale) {
    return m_foregroundParam != ParamInfo::SpeakerMix &&
           m_canvas->setValueViewport(centerRatio, verticalScale);
}

void ParamEditorView::resetDocumentScopedToolState() {
    const auto option = appOptions->general();
    setForegroundParameter(option->defaultForegroundParam);
    setBackgroundParameter(option->defaultBackgroundParam);
    setParameterEditMode(EditorViewGlobal::ParameterEditMode::Draw);
    setValueViewport(0.5, 1.0);
}

bool ParamEditorView::focusEditor() {
    if (!m_clip || !m_canvas->isVisible() || !m_canvas->window())
        return false;
    auto *focus = m_emptyState && m_emptyState->isVisible() ? m_emptyState : m_canvas;
    focus->forceActiveFocus(Qt::OtherFocusReason);
    return hasEditorFocus();
}

bool ParamEditorView::hasEditorFocus() const {
    auto *surface = m_quickContent->window();
    auto *focus = surface ? surface->activeFocusItem() : nullptr;
    return focus && (focus == m_quickContent || m_quickContent->isAncestorOf(focus));
}

void ParamEditorView::onForegroundChanged(const ParamInfo::Name name) {
    m_foregroundParam = name;
    if (name == ParamInfo::SpeakerMix) {
        qDebug() << "foreground changed to Speaker Mix";
        m_infoArea->clearParamProperties();
        m_canvas->setForeground(name, *paramUtils->getPropertiesByName(name));

        auto *mixView = m_canvas->speakerMixView();
        if (mixView && m_clip) {
            mixView->setReferenceSpeakers(m_clip->singerInfo().speakers());
            mixView->setSpeakerMixData(m_clip->speakerMixData());
        }
        refreshSpeakerMixToolBar();
        refreshParameterSupportState();
        return;
    }
    qDebug() << "foreground changed" << paramUtils->nameFromType(name);
    m_infoArea->setParamProperties(*paramUtils->getPropertiesByName(name));
    m_canvas->setForeground(name, *paramUtils->getPropertiesByName(name));
    refreshParameterSupportState();
}

void ParamEditorView::onBackgroundChanged(const ParamInfo::Name name) {
    m_backgroundParam = name;
    qDebug() << "background changed"
             << (name == ParamInfo::Unknown ? QStringLiteral("(None)")
                                            : paramUtils->nameFromType(name));
    m_canvas->setBackground(name, *paramUtils->getPropertiesByName(name));
    refreshParameterSupportState();
}

void ParamEditorView::onPreviousKeyframe() const {
    auto *mixView = m_canvas->speakerMixView();
    if (!m_clip || !mixView)
        return;

    const double currentTick = playbackController->position() - m_clip->start();
    const double prevTick = mixView->previousKeyframeTick(currentTick);
    if (prevTick >= 0) {
        const double projectTick = m_clip->start() + prevTick;
        m_canvas->setViewportCenterAtTick(projectTick);
        playbackController->setPosition(projectTick);
    }
}

void ParamEditorView::onNextKeyframe() const {
    auto *mixView = m_canvas->speakerMixView();
    if (!m_clip || !mixView)
        return;

    const double currentTick = playbackController->position() - m_clip->start();
    const double nextTick = mixView->nextKeyframeTick(currentTick);
    if (nextTick >= 0) {
        const double projectTick = m_clip->start() + nextTick;
        m_canvas->setViewportCenterAtTick(projectTick);
        playbackController->setPosition(projectTick);
    }
}

void ParamEditorView::onSpeakerMixEdited(const SpeakerMixData &data) const {
    if (!m_clip)
        return;

    const auto normalized = normalizeSpeakerMixData(data);
    if (normalized == m_clip->speakerMixData())
        return;

    if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
        runtime->parameters().replaceClipSpeakerMix(commandContext(*runtime),
                                                    Automation::ClipId(m_clip->id()), normalized);
}

void ParamEditorView::onEmptyStateAction() {
    const auto action = m_emptyStateAction;
    const auto parameter = m_emptyStateParameter;
    if (action == EmptyStateAction::EditUnsupportedParameter && parameter != ParamInfo::Unknown)
        m_unsupportedParameterPromptState.acknowledge(parameter);
    hideEmptyState();
    if (action == EmptyStateAction::EditUnsupportedParameter)
        refreshParameterSupportState();
    else if (action == EmptyStateAction::EnableDynamicMix)
        onEnableDynamicMix();
}

void ParamEditorView::onEnableDynamicMix() {
    if (!m_clip)
        return;

    const auto data = dataWithDynamicEnabled(m_clip->speakerMixData());
    if (data.mode != SingerSourceMode::DynamicMix)
        return;

    if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
        runtime->parameters().enableClipDynamicSpeakerMix(
            commandContext(*runtime), Automation::ClipId(m_clip->id()), m_clip->singerInfo(),
            m_clip->speakerInfo(), data);
}

void ParamEditorView::onBypassDynamicMix() const {
    if (!m_clip || m_clip->usesTrackVoiceContext())
        return;

    auto data = m_clip->speakerMixData();
    if (!isDynamicMixActive(data))
        return;

    data.dynamicBypassed = true;
    onSpeakerMixEdited(data);
}

void ParamEditorView::onResumeDynamicMix() const {
    if (!m_clip || m_clip->usesTrackVoiceContext())
        return;

    auto data = m_clip->speakerMixData();
    if (!isDynamicMixBypassed(data))
        return;

    data.dynamicBypassed = false;
    onSpeakerMixEdited(data);
}

void ParamEditorView::onStopDynamicMix() {
    if (!m_clip || m_clip->usesTrackVoiceContext() || m_stopDynamicMixDialog)
        return;

    const QPointer runtime(AppContext::instance<Automation::CoreRuntime>());
    const auto data = m_clip->speakerMixData();
    if (!runtime || data.dynamicKeyframes.isEmpty())
        return;
    const auto documentId = runtime->documentVersion().documentId;

    constexpr int keepDynamicMixButtonId = 0;
    constexpr int stopDynamicMixButtonId = 1;
    auto *dialog = new MessageDialog(
        tr("Stop using dynamic speaker mix?"),
        tr("This will delete all dynamic mix keyframes and return this clip to fixed mix."),
        m_quickContent->window());
    m_stopDynamicMixDialog = dialog;
    dialog->setHeading(tr("Stop using dynamic speaker mix?"));
    dialog->setProjectModal();
    dialog->addAccentButton(tr("停止使用动态混合"), stopDynamicMixButtonId,
                            QDialogButtonBox::AcceptRole);
    dialog->addButton(tr("取消"), keepDynamicMixButtonId, QDialogButtonBox::RejectRole);
    connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
    connect(m_clip, &QObject::destroyed, dialog, &MessageDialog::reject);
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    connect(dialog, &MessageDialog::buttonChosen, this,
            [this, runtime, documentId, target = QPointer(m_clip), data](int choice) {
                m_stopDynamicMixDialog.clear();
                if (choice != stopDynamicMixButtonId || !runtime || !target || target != m_clip ||
                    runtime->documentVersion().documentId != documentId ||
                    target->usesTrackVoiceContext() || target->speakerMixData() != data)
                    return;
                runtime->parameters().replaceClipSpeakerMix(
                    commandContext(*runtime), Automation::ClipId(target->id()),
                    dataWithDynamicStopped(data));
            }, Qt::SingleShotConnection);
    dialog->show();
    dialog->requestActivate();
}

void ParamEditorView::refreshSpeakerMixToolBar() {
    auto *mixView = m_canvas->speakerMixView();
    if (mixView && m_clip) {
        mixView->setReferenceSpeakers(m_clip->singerInfo().speakers());
        mixView->setSpeakerMixData(m_clip->speakerMixData());
    }

    QStringList names;
    QList<QColor> colors;
    if (mixView) {
        for (const auto &speaker : mixView->speakers()) {
            names.append(speaker.name);
            colors.append(speaker.color);
        }
    }
    m_toolBar->setSpeakers(names, colors);

    const auto data = m_clip ? normalizeSpeakerMixData(m_clip->speakerMixData()) : SpeakerMixData();
    SpeakerMixDynamicUiState state = SpeakerMixDynamicUiState::Unavailable;
    if (isDynamicMixActive(data)) {
        state = SpeakerMixDynamicUiState::Active;
    } else if (isDynamicMixBypassed(data)) {
        state = SpeakerMixDynamicUiState::Bypassed;
    } else if (hasFixedMixBase(data)) {
        state = SpeakerMixDynamicUiState::NotEnabled;
    }
    m_toolBar->setSpeakerMixDynamicState(state);
    refreshSpeakerMixEmptyState(data);
}

void ParamEditorView::refreshSpeakerMixEmptyState(const SpeakerMixData &data) {
    const auto *mixView = m_canvas->speakerMixView();
    if (!mixView || !mixView->isVisible()) {
        if (m_emptyStateKind == EmptyStateKind::SpeakerMix)
            hideEmptyState();
        return;
    }

    if (!data.dynamicKeyframes.isEmpty()) {
        hideEmptyState();
        return;
    }

    if (!hasFixedMixBase(data)) {
        setEmptyState(EmptyStateKind::SpeakerMix, tr("Dynamic mix is unavailable"),
                      tr("Choose a fixed speaker mix preset with at least two speakers before "
                         "enabling dynamic mix."),
                      std::nullopt);
        return;
    }

    if (m_clip && m_clip->usesTrackVoiceContext()) {
        setEmptyState(EmptyStateKind::SpeakerMix, tr("Enable clip dynamic mix?"),
                      tr("This clip is following the track. Enabling dynamic mix will copy the "
                         "current track speaker mix to this clip and stop following the track."),
                      tr("Copy and Enable Dynamic Mix"), EmptyStateAction::EnableDynamicMix);
        return;
    }

    setEmptyState(EmptyStateKind::SpeakerMix, tr("Enable Dynamic Mix"),
                  tr("Create the first keyframe from the current fixed speaker mix."),
                  tr("Enable Dynamic Mix"), EmptyStateAction::EnableDynamicMix);
}

void ParamEditorView::refreshParameterSupportState() {
    const auto isSupported = [this](const ParamInfo::Name name) {
        return !m_clip || paramUtils->isSupportedBySinger(name, m_clip->singerInfo());
    };
    const bool foregroundSupported = isSupported(m_foregroundParam);
    const bool backgroundSupported = isSupported(m_backgroundParam);
    m_canvas->setForegroundBaseCurveVisible(foregroundSupported);
    m_canvas->setBackgroundBaseCurveVisible(backgroundSupported);

    if (m_foregroundParam == ParamInfo::SpeakerMix)
        return;

    if (!m_unsupportedParameterPromptState.shouldPrompt(m_foregroundParam, foregroundSupported)) {
        hideEmptyState();
        return;
    }

    const auto showUnsupportedState = [this] {
        setEmptyState(EmptyStateKind::UnsupportedParameter, {},
                      tr("The selected singer does not support this parameter."), tr("Edit Anyway"),
                      EmptyStateAction::EditUnsupportedParameter, m_foregroundParam);
    };
    showUnsupportedState();
}

void ParamEditorView::setEmptyState(const EmptyStateKind kind, const QString &title,
                                    const QString &message,
                                    const std::optional<QString> &actionText,
                                    const EmptyStateAction action,
                                    const ParamInfo::Name parameter) {
    m_emptyStateKind = kind;
    m_emptyStateAction = actionText ? action : EmptyStateAction::None;
    m_emptyStateParameter = parameter;
    if (m_emptyState) {
        const auto &speakers = m_canvas->speakerMixView()->speakers();
        const auto underlay = kind == EmptyStateKind::SpeakerMix && !speakers.isEmpty()
                                  ? speakers.first().fillColor : QColor(Qt::transparent);
        m_emptyState->setProperty("speakerFill", underlay);
        m_emptyState->setProperty("title", title);
        m_emptyState->setProperty("message", message);
        m_emptyState->setProperty("actionLabel", actionText.value_or(QString{}));
        m_canvas->setEditorInputBlocked(true);
        m_emptyState->setVisible(true);
        if (m_canvas->hasFocus() || m_canvas->hasActiveFocus())
            m_emptyState->forceActiveFocus();
    }
}

void ParamEditorView::hideEmptyState() {
    m_emptyStateKind = EmptyStateKind::None;
    m_emptyStateAction = EmptyStateAction::None;
    m_emptyStateParameter = ParamInfo::Unknown;
    if (m_emptyState) {
        if (m_emptyState->hasActiveFocus())
            m_canvas->forceActiveFocus();
        m_emptyState->setVisible(false);
        m_canvas->setEditorInputBlocked(false);
    }
}

bool ParamEditorView::hasFixedMixBase(const SpeakerMixData &data) {
    const auto normalized = normalizeSpeakerMixData(data);
    return normalized.mode == SingerSourceMode::FixedMix && normalized.sources.size() >= 2 &&
           normalized.fixedWeights.size() == normalized.sources.size() - 1;
}

SpeakerMixData ParamEditorView::dataWithDynamicEnabled(const SpeakerMixData &data) {
    auto result = normalizeSpeakerMixData(data);
    if (!hasFixedMixBase(result) && result.dynamicKeyframes.isEmpty())
        return {};

    result.mode = SingerSourceMode::DynamicMix;
    result.dynamicBypassed = false;
    if (result.dynamicKeyframes.isEmpty())
        result.dynamicKeyframes.append({0, result.fixedWeights});
    return normalizeSpeakerMixData(result);
}

SpeakerMixData ParamEditorView::dataWithDynamicStopped(const SpeakerMixData &data) {
    auto result = normalizeSpeakerMixData(data);
    if (result.dynamicKeyframes.isEmpty())
        return result;

    const int explicitWeightCount = result.sources.size() - 1;
    if (result.fixedWeights.size() != explicitWeightCount)
        result.fixedWeights = result.dynamicKeyframes.first().weights;
    result.dynamicKeyframes.clear();
    result.mode = SingerSourceMode::FixedMix;
    result.dynamicBypassed = false;
    return normalizeSpeakerMixData(result);
}
