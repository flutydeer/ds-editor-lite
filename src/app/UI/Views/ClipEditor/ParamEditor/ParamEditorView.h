#ifndef PARAMEDITORVIEW_H
#define PARAMEDITORVIEW_H

#include <lite/ProjectModel/AppModel/ParamProperties.h>
#include <lite/ProjectModel/AppModel/Params.h>
#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include "Interface/EditorInteraction.h"
#include "Interface/EditorViewState.h"
#include "UnsupportedParameterPromptState.h"

#include <QPointer>
#include <QObject>

#include <optional>

class SingingClip;
class ParamEditorCanvas;
class ParamEditorToolBarView;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)
class MessageDialog;

class ParamEditorView final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString upperValue MEMBER m_upperValue NOTIFY axisChanged)
    Q_PROPERTY(QString lowerValue MEMBER m_lowerValue NOTIFY axisChanged)
    Q_PROPERTY(QString noticeTitle MEMBER m_noticeTitle NOTIFY noticeChanged)
    Q_PROPERTY(QString noticeMessage MEMBER m_noticeMessage NOTIFY noticeChanged)
    Q_PROPERTY(QString noticeAction MEMBER m_noticeAction NOTIFY noticeChanged)

public:
    explicit ParamEditorView(QObject *parent = nullptr);
    ~ParamEditorView() override;
    void setDataContext(SingingClip *clip);
    void setTrackColorIndex(int index);
    [[nodiscard]] ParamEditorCanvas *canvasItem() const;
    [[nodiscard]] ParameterEditorViewState viewState() const;
    [[nodiscard]] bool hasDataContext() const;
    bool setForegroundParameter(ParamInfo::Name name);
    bool setBackgroundParameter(ParamInfo::Name name);
    bool swapParameters();
    bool setParameterEditMode(EditorViewGlobal::ParameterEditMode mode);
    bool setValueViewport(double centerRatio, double verticalScale);
    // Document switch: the parameter pair, the edit mode and the value viewport
    // return to the defaults configured in AppOptions.
    void resetDocumentScopedToolState();
    bool focusEditor();
    [[nodiscard]] bool hasEditorFocus() const;
    void attachQuickPresentation(QQuickItem *slot);
    [[nodiscard]] QQuickItem *quickContent() const { return m_quickContent; }
    static constexpr int minimumHeight() { return 128; }

    Q_INVOKABLE void attachPanes(QQuickItem *canvas, QQuickItem *toolbar);
    Q_INVOKABLE void onEmptyStateAction();

signals:
    void noticeChanged();
    void axisChanged();

public slots:
    void onForegroundChanged(ParamInfo::Name name);
    void onBackgroundChanged(ParamInfo::Name name);

private slots:
    void onPreviousKeyframe() const;
    void onNextKeyframe() const;
    void onSpeakerMixEdited(const SpeakerMixModel::SpeakerMixData &data) const;
    void onEnableDynamicMix();
    void onBypassDynamicMix() const;
    void onResumeDynamicMix() const;
    void onStopDynamicMix();
    void refreshSpeakerMixToolBar();

private:
    enum class EmptyStateKind { None, SpeakerMix, UnsupportedParameter };
    enum class EmptyStateAction { None, EnableDynamicMix, EditUnsupportedParameter };

    void refreshSpeakerMixEmptyState(const SpeakerMixModel::SpeakerMixData &data);
    void refreshParameterSupportState();
    void setEmptyState(EmptyStateKind kind, const QString &title, const QString &message,
                       const std::optional<QString> &actionText,
                       EmptyStateAction action = EmptyStateAction::None,
                       ParamInfo::Name parameter = ParamInfo::Unknown);
    void hideEmptyState();
    static bool hasFixedMixBase(const SpeakerMixModel::SpeakerMixData &data);
    static SpeakerMixModel::SpeakerMixData
        dataWithDynamicEnabled(const SpeakerMixModel::SpeakerMixData &data);
    static SpeakerMixModel::SpeakerMixData
        dataWithDynamicStopped(const SpeakerMixModel::SpeakerMixData &data);
    void executeEditCommand(EditorInteraction::Command command) const;
    void setAxisLabels(const ParamProperties &properties);

    SingingClip *m_clip = nullptr;
    QPointer<MessageDialog> m_stopDynamicMixDialog;
    ParamEditorCanvas *m_canvas;
    QString m_upperValue;
    QString m_lowerValue;
    ParamEditorToolBarView *m_toolBar;
    QString m_noticeTitle;
    QString m_noticeMessage;
    QString m_noticeAction;
    QQuickItem *m_emptyState = nullptr;
    QQuickItem *m_quickContent = nullptr;
    EmptyStateKind m_emptyStateKind = EmptyStateKind::None;
    EmptyStateAction m_emptyStateAction = EmptyStateAction::None;
    ParamInfo::Name m_emptyStateParameter = ParamInfo::Unknown;
    ParamInfo::Name m_foregroundParam = ParamInfo::Breathiness;
    ParamInfo::Name m_backgroundParam = ParamInfo::Tension;
    UnsupportedParameterPromptState m_unsupportedParameterPromptState;
};

#endif // PARAMEDITORVIEW_H
