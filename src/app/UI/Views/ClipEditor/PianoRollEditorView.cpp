#include "PianoRollEditorView.h"

#include "Controller/PlaybackController.h"
#include "ParamEditor/ParamEditorCanvas.h"
#include "ParamEditor/ParamEditorView.h"
#include "PianoRoll/PianoRollView.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <QQmlComponent>
#include <QQuickItem>

PianoRollEditorView::PianoRollEditorView(QObject *parent)
    : QObject(parent),
      m_pianoRollView(new PianoRollView(this)),
      m_paramEditorView(new ParamEditorView(this)) {

    const auto parameterCanvas = m_paramEditorView->canvasItem();
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            [=](const double tick) { m_pianoRollView->setPlaybackPosition(tick); });
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            [=](const double tick) { parameterCanvas->setPlaybackPosition(tick); });
    connect(playbackController, &PlaybackController::lastPositionChanged, this,
            [=](const double tick) {
                m_pianoRollView->setLastPlaybackPosition(tick);
                parameterCanvas->setLastPlaybackPosition(tick);
            });
    connect(m_pianoRollView, &PianoRollView::scaleChanged, [=](const double sx) {
        parameterCanvas->setScaleX(sx);
        parameterCanvas->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
    });
    connect(m_pianoRollView, &PianoRollView::horizontalBarValueChanged, this, [=] {
        parameterCanvas->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
    });
    connect(parameterCanvas, &ParamEditorCanvas::wheelHorScale, m_pianoRollView,
            &PianoRollView::onWheelHorScale);
    connect(parameterCanvas, &ParamEditorCanvas::horizontalZoomRequested, m_pianoRollView,
            &PianoRollView::setTimeViewport);
    connect(parameterCanvas, &ParamEditorCanvas::wheelHorScroll, m_pianoRollView,
            &PianoRollView::onWheelHorScroll);
    // A finger pan over the parameter panel scrolls the shared timeline, so it
    // goes to the piano roll exactly like Shift + wheel does. Only the delta is
    // forwarded: the panel's own scroll range is narrower than the piano roll's,
    // and copying a value would clamp the timeline short of its end. The panel
    // then follows through the connection above, so the two never drift apart.
    connect(parameterCanvas, &ParamEditorCanvas::horizontalPanRequested, this,
            [=, remainder = 0.0](const double delta) mutable {
                // The content follows the finger, so the scroll bar moves the
                // other way; the remainder carries the sub-pixel part over.
                remainder -= delta;
                const auto step = qRound(remainder);
                if (step == 0)
                    return;
                remainder -= step;
                m_pianoRollView->setHorizontalBarValue(m_pianoRollView->horizontalBarValue() +
                                                       step);
            });
}

PianoRollEditorView::~PianoRollEditorView() {
    attachQuickPresentation(nullptr);
    if (m_quickContent)
        disconnect(m_quickContent, nullptr, this, nullptr);
    delete m_quickContent;
}

void PianoRollEditorView::ensureQuickPresentation() {
    if (m_quickContent)
        return;

    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/PianoRollEditorPane.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"controller", QVariant::fromValue(this)},
         {"pianoMinimumHeight", m_pianoRollView->minimumHeight()},
         {"parameterMinimumHeight", m_paramEditorView->minimumHeight()}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    m_quickContent->setParent(this);
}

void PianoRollEditorView::attachRegions(QQuickItem *piano, QQuickItem *parameters) {
    m_pianoRollView->attachQuickPresentation(piano);
    m_paramEditorView->attachQuickPresentation(parameters);
}

void PianoRollEditorView::attachQuickPresentation(QQuickItem *slot) {
    if (slot)
        ensureQuickPresentation();
    if (m_quickContent)
        m_quickContent->setParentItem(slot);
}

PianoRollView *PianoRollEditorView::pianoRollView() const {
    return m_pianoRollView;
}

ParamEditorView *PianoRollEditorView::paramEditorView() const {
    return m_paramEditorView;
}

bool PianoRollEditorView::regionVisible(const EditorViewGlobal::Region region) const {
    if (region == EditorViewGlobal::Region::PianoRoll)
        return m_showPiano;
    if (region == EditorViewGlobal::Region::Parameters)
        return m_showParameters;
    return false;
}

void PianoRollEditorView::setDataContext(SingingClip *clip) {
    if (m_hasClip != (clip != nullptr)) {
        m_hasClip = clip != nullptr;
        emit hasClipChanged();
    }
    m_pianoRollView->setDataContext(clip);
    m_paramEditorView->setDataContext(clip);

    const auto parameterCanvas = m_paramEditorView->canvasItem();
    parameterCanvas->setScaleX(m_pianoRollView->scaleX());
    parameterCanvas->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
}

bool PianoRollEditorView::setRegionVisibility(const bool pianoRollVisible,
                                              const bool parametersVisible) {
    if (!pianoRollVisible && !parametersVisible)
        return false;
    ensureQuickPresentation();
    if (m_showPiano != pianoRollVisible || m_showParameters != parametersVisible) {
        m_showPiano = pianoRollVisible;
        m_showParameters = parametersVisible;
        emit regionsChanged();
    }
    return true;
}

bool PianoRollEditorView::showRegion(const EditorViewGlobal::Region region) {
    if (region != EditorViewGlobal::Region::PianoRoll &&
        region != EditorViewGlobal::Region::Parameters) {
        return false;
    }
    return regionVisible(region) || setRegionVisibility(true, true);
}

bool PianoRollEditorView::focusRegion(const EditorViewGlobal::Region region) {
    if (!showRegion(region))
        return false;
    return region == EditorViewGlobal::Region::PianoRoll ? m_pianoRollView->focusEditor()
                                                         : m_paramEditorView->focusEditor();
}
