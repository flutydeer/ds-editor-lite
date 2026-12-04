#include "PianoRollEditorView.h"

#include "Controller/PlaybackController.h"
#include "ParamEditor/ParamEditorGraphicsView.h"
#include "ParamEditor/ParamEditorView.h"
#include "PianoRoll/PianoRollView.h"
#include "UI/Utils/EditorQmlEngine.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QQmlComponent>
#include <QQuickItem>

PianoRollEditorView::PianoRollEditorView(QWidget *parent)
    : QWidget(parent),
      m_pianoRollView(new PianoRollView(this, PianoRollView::Presentation::Quick)),
      m_paramEditorView(new ParamEditorView(this)) {

    const auto paramGraphicsView = m_paramEditorView->graphicsView();
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            [=](const double tick) { m_pianoRollView->setPlaybackPosition(tick); });
    connect(playbackController, &PlaybackController::visualPositionChanged, this,
            [=](const double tick) { paramGraphicsView->setPlaybackPosition(tick); });
    connect(playbackController, &PlaybackController::lastPositionChanged, this,
            [=](const double tick) {
                m_pianoRollView->setLastPlaybackPosition(tick);
                paramGraphicsView->setLastPlaybackPosition(tick);
            });
    connect(m_pianoRollView, &PianoRollView::scaleChanged, [=](const double sx) {
        paramGraphicsView->setScaleX(sx);
        paramGraphicsView->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
    });
    connect(m_pianoRollView, &PianoRollView::horizontalBarValueChanged, this, [=] {
        paramGraphicsView->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
    });
    connect(paramGraphicsView, &ParamEditorGraphicsView::wheelHorScale, m_pianoRollView,
            &PianoRollView::onWheelHorScale);
    connect(paramGraphicsView, &ParamEditorGraphicsView::horizontalZoomRequested, m_pianoRollView,
            &PianoRollView::setTimeViewport);
    connect(paramGraphicsView, &ParamEditorGraphicsView::wheelHorScroll, m_pianoRollView,
            &PianoRollView::onWheelHorScroll);
    // A finger pan over the parameter panel scrolls the shared timeline, so it
    // goes to the piano roll exactly like Shift + wheel does. Only the delta is
    // forwarded: the panel's own scroll range is narrower than the piano roll's,
    // and copying a value would clamp the timeline short of its end. The panel
    // then follows through the connection above, so the two never drift apart.
    connect(paramGraphicsView, &ParamEditorGraphicsView::horizontalPanRequested, this,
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
}

void PianoRollEditorView::ensureQuickPresentation() {
    if (m_quickContent)
        return;

    QQmlComponent component(&sharedEditorQmlEngine(),
                            QUrl(QStringLiteral("qrc:/ui/PianoRollEditorPane.qml")));
    m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"pianoMinimumHeight", m_pianoRollView->minimumHeight()},
         {"parameterMinimumHeight", m_paramEditorView->minimumHeight()}}));
    if (!m_quickContent)
        qFatal("%s", qPrintable(component.errorString()));
    m_quickContent->setParent(this);
    auto *piano = m_quickContent->property("pianoSlot").value<QQuickItem *>();
    auto *parameters = m_quickContent->property("parameterSlot").value<QQuickItem *>();
    connect(m_quickContent, &QQuickItem::parentChanged, this,
            [this, piano, parameters](QQuickItem *parent) {
                m_pianoRollView->attachQuickPresentation(parent ? piano : nullptr);
                m_paramEditorView->attachQuickPresentation(parent ? parameters : nullptr);
            });
    const auto updateAppearance = [this] {
        const auto *theme = ThemeManager::instance();
        m_quickContent->setProperty(
            "backgroundColor", theme->semanticColor(QStringLiteral("piano.roll.background")));
        m_quickContent->setProperty(
            "dividerColor", theme->semanticColor(QStringLiteral("selection.border")));
    };
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, updateAppearance);
    updateAppearance();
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
        return !m_quickContent || m_quickContent->property("showPiano").toBool();
    if (region == EditorViewGlobal::Region::Parameters)
        return !m_quickContent || m_quickContent->property("showParameters").toBool();
    return false;
}

void PianoRollEditorView::setDataContext(SingingClip *clip) const {
    m_pianoRollView->setDataContext(clip);
    m_paramEditorView->setDataContext(clip);

    const auto paramGraphicsView = m_paramEditorView->graphicsView();
    paramGraphicsView->setScaleX(m_pianoRollView->scaleX());
    paramGraphicsView->setHorizontalBarValue(m_pianoRollView->horizontalBarValue());
}

bool PianoRollEditorView::setRegionVisibility(const bool pianoRollVisible,
                                              const bool parametersVisible) {
    if (!pianoRollVisible && !parametersVisible)
        return false;
    ensureQuickPresentation();
    m_quickContent->setProperty("showPiano", pianoRollVisible);
    m_quickContent->setProperty("showParameters", parametersVisible);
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
