#ifndef CLIPEDITVIEW_H
#define CLIPEDITVIEW_H

#include "PianoRollEditorView.h"
#include "Interface/EditorViewState.h"
#include <lite/History/HistoryFocus.h>
#include "UI/Views/Common/TabPanelPage.h"

#include <QPointer>

class ParamEditorView;
class PianoRollView;
class AudioView;
class ClipEditorToolBarView;
class Track;
class Curve;
class Clip;
class SingingClip;
class AudioClip;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)

class ClipEditorView final : public TabPanelPage {
    Q_OBJECT
    Q_PROPERTY(bool hasClip READ isToolBarVisible NOTIFY toolBarChanged)

public:
    [[nodiscard]] QString tabId() const override;
    [[nodiscard]] QString tabName() const override;
    [[nodiscard]] AppGlobal::PanelType panelType() const override;
    [[nodiscard]] bool hasToolBar() const override;
    [[nodiscard]] QSize toolBarSizeHint() const override;
    [[nodiscard]] QSize toolBarMinimumSizeHint() const override;
    [[nodiscard]] ClipEditorToolBarView *toolbarView() const;
    [[nodiscard]] PianoRollView *pianoRollView() const {
        return m_pianoRollEditorView->pianoRollView();
    }
    [[nodiscard]] ParamEditorView *paramEditorView() const {
        return m_pianoRollEditorView->paramEditorView();
    }
    [[nodiscard]] QQuickItem *quickContent() const;
    void attachQuickContent(QQuickItem *slot) override;
    Q_INVOKABLE void attachEditor(QQuickItem *slot) { m_editorSlot = slot; }
    void attachQuickToolBar(QQuickItem *slot) override;
    [[nodiscard]] bool isToolBarVisible() const override;

    explicit ClipEditorView(QObject *parent = nullptr);
    ~ClipEditorView() override;

    [[nodiscard]] PianoRollViewState viewState() const;
    [[nodiscard]] ParameterEditorViewState parameterViewState() const;
    [[nodiscard]] EditorViewGlobal::Region focusedRegion() const;
    [[nodiscard]] bool regionVisible(EditorViewGlobal::Region region) const;
    [[nodiscard]] bool hasActiveSingingClip() const;
    [[nodiscard]] bool supportsEditMode(EditorViewGlobal::PianoRollEditMode mode) const;
    bool centerAt(double tick, double keyIndex) const;
    bool setViewScale(double horizontalScale, double verticalScale) const;
    bool setTimeViewport(double centerTick, double horizontalScale) const;
    bool setPitchViewport(double centerKeyIndex, double verticalScale) const;
    bool setEditMode(EditorViewGlobal::PianoRollEditMode mode);
    bool setRegionVisibility(bool pianoRollVisible, bool parametersVisible) const;
    bool showRegion(EditorViewGlobal::Region region) const;
    bool focusRegion(EditorViewGlobal::Region region) const;
    bool setParameterForeground(ParamInfo::Name name) const;
    bool setParameterBackground(ParamInfo::Name name) const;
    bool swapParameters() const;
    bool setParameterEditMode(EditorViewGlobal::ParameterEditMode mode) const;
    bool setParameterValueViewport(double centerRatio, double verticalScale) const;
    [[nodiscard]] HistoryFocusVisibility focusVisibility(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus) const;
    bool revealFocus(const HistoryFocus &focus, bool animated) const;
    void previewActiveClipTrackColor(int colorIndex) const;
    // Document switch: plays back the default viewport and tool state. The layout
    // and the active clip presentation keep whatever they currently show.
    void resetDocumentScopedViewState();

public slots:
    void onModelChanged();
    void onActiveClipChanged(int clipId);

private:
    // Which editor the page currently hosts. The piano roll and the audio view
    // are mutually exclusive, and a few queries have no meaning in audio mode.
    enum class EditorMode { None, Singing, Audio };

    void moveToSingingClipState(SingingClip *clip);
    void moveToAudioClipState(AudioClip *clip);
    void moveToNullClipState();
    void refreshPresentation();
    void resetPianoRollViewportRange() const;
    void refreshTrackPresentation();

    ClipEditorToolBarView *m_toolbarView;
    PianoRollEditorView *m_pianoRollEditorView;
    AudioView *m_audioView;
    EditorMode m_editorMode = EditorMode::None;
    bool m_hasActiveClip = false;
    QMetaObject::Connection m_trackColorConnection;
    QMetaObject::Connection m_clipPropertyConnection;
    QPointer<Track> m_presentationTrack;
    QQuickItem *m_quickContent = nullptr;
    QQuickItem *m_editorSlot = nullptr;

    void reset();
    void applyTrackColor(int colorIndex) const;
};



#endif // CLIPEDITVIEW_H
