#include "PianoRollEditorView.h"

#include "Controller/PlaybackController.h"
#include "ParamEditor/ParamEditorGraphicsView.h"
#include "ParamEditor/ParamEditorView.h"
#include "PianoRoll/PianoRollView.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include <QQmlComponent>
#include <QQuickItem>
#include <QScrollBar>

#include <algorithm>

PianoRollEditorView::PianoRollEditorView(QWidget *parent) : OverlaySplitter(Qt::Vertical, parent) {
    setContentsMargins(0, 0, 0, 0);

    m_pianoRollView = new PianoRollView;
    m_paramEditorView = new ParamEditorView;
    addWidget(m_pianoRollView);
    addWidget(m_paramEditorView);

    setCollapsible(0, false);
    // 让参数面板在剪辑编辑器调整高度时尽量保持高度不变，优先调整钢琴卷帘区域的高度
    setStretchFactor(0, 100);
    setStretchFactor(1, 1);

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
    disconnect(m_slotDestroyed);
    m_pianoRollView->attachQuickPresentation(nullptr);
    m_paramEditorView->attachQuickPresentation(nullptr);
}

void PianoRollEditorView::attachQuickPresentation(QQuickItem *slot) {
    const bool attached = slot != nullptr;
    if (m_quickAttached == attached && m_quickSlot == slot)
        return;

    const bool firstAttachment = !m_quickContent;
    if (firstAttachment) {
        QQmlComponent component(m_paramEditorView->graphicsView()->engine(),
                                QUrl(QStringLiteral("qrc:/ui/PianoRollEditorPane.qml")));
        m_quickContent = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
            {{"pianoMinimumHeight", m_pianoRollView->minimumHeight()},
             {"parameterMinimumHeight", m_paramEditorView->minimumHeight()}}));
        if (!m_quickContent)
            qFatal("%s", qPrintable(component.errorString()));
        m_quickContent->setParent(this);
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
    if (attached && !m_quickAttached && (firstAttachment || isVisible())) {
        const auto current = sizes();
        if (current.size() == 2 && current.at(0) + current.at(1) > 0) {
            m_quickContent->setProperty("showPiano", current.at(0) > 0);
            m_quickContent->setProperty("showParameters", current.at(1) > 0);
            if (current.at(0) > 0 && current.at(1) > 0)
                m_quickContent->setProperty("parameterExtent", current.at(1));
        }
    }

    disconnect(m_slotDestroyed);
    m_quickSlot = slot;
    const bool changed = m_quickAttached != attached;
    m_quickAttached = attached;
    if (slot) {
        m_quickContent->setParentItem(slot);
        m_slotDestroyed = connect(slot, &QObject::destroyed, this,
                                  [this] { attachQuickPresentation(nullptr); });
    }
    if (changed) {
        const auto pane = [this, slot](const char *name) {
            return slot ? m_quickContent->property(name).value<QQuickItem *>() : nullptr;
        };
        m_pianoRollView->attachQuickPresentation(pane("pianoSlot"));
        m_paramEditorView->attachQuickPresentation(pane("parameterSlot"));
    }
    if (!slot) {
        const int total = std::max(3, height());
        const bool piano = m_quickContent->property("showPiano").toBool();
        const bool params = m_quickContent->property("showParameters").toBool();
        const int requested = m_quickContent->property("parameterExtent").toInt();
        int lower = params ? total : 0;
        if (piano && params)
            lower = requested > 0 ? std::min(total - 1, requested) : total / 3;
        setSizes({total - lower, lower});
        m_quickContent->setParentItem(nullptr);
    }
}

PianoRollView *PianoRollEditorView::pianoRollView() const {
    return m_pianoRollView;
}

ParamEditorView *PianoRollEditorView::paramEditorView() const {
    return m_paramEditorView;
}

bool PianoRollEditorView::regionVisible(const EditorViewGlobal::Region region) const {
    if (m_quickAttached) {
        if (region == EditorViewGlobal::Region::PianoRoll)
            return m_quickContent->property("showPiano").toBool();
        if (region == EditorViewGlobal::Region::Parameters)
            return m_quickContent->property("showParameters").toBool();
        return false;
    }
    const auto currentSizes = sizes();
    if (currentSizes.size() < 2)
        return false;
    if (region == EditorViewGlobal::Region::PianoRoll)
        return currentSizes.at(0) > 0;
    if (region == EditorViewGlobal::Region::Parameters)
        return currentSizes.at(1) > 0;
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
    if (m_quickAttached) {
        m_quickContent->setProperty("showPiano", pianoRollVisible);
        m_quickContent->setProperty("showParameters", parametersVisible);
        return true;
    }
    const auto currentSizes = sizes();
    if (currentSizes.size() < 2)
        return false;
    const auto currentPianoRollVisible = currentSizes.at(0) > 0;
    const auto currentParametersVisible = currentSizes.at(1) > 0;
    if (currentPianoRollVisible == pianoRollVisible &&
        currentParametersVisible == parametersVisible) {
        return true;
    }
    const auto total = std::max(3, currentSizes.at(0) + currentSizes.at(1));
    if (pianoRollVisible && parametersVisible)
        setSizes({total * 2 / 3, total / 3});
    else if (pianoRollVisible)
        setSizes({total, 0});
    else
        setSizes({0, total});
    return regionVisible(EditorViewGlobal::Region::PianoRoll) == pianoRollVisible &&
           regionVisible(EditorViewGlobal::Region::Parameters) == parametersVisible;
}

bool PianoRollEditorView::showRegion(const EditorViewGlobal::Region region) {
    if (region != EditorViewGlobal::Region::PianoRoll &&
        region != EditorViewGlobal::Region::Parameters) {
        return false;
    }
    if (m_quickAttached)
        return regionVisible(region) || setRegionVisibility(true, true);
    const auto currentSizes = sizes();
    if (currentSizes.size() < 2)
        return false;
    if ((region == EditorViewGlobal::Region::Parameters && currentSizes.at(1) == 0) ||
        (region == EditorViewGlobal::Region::PianoRoll && currentSizes.at(0) == 0)) {
        const auto total = std::max(3, currentSizes.at(0) + currentSizes.at(1));
        setSizes({total * 2 / 3, total / 3});
    }
    return true;
}

bool PianoRollEditorView::focusRegion(const EditorViewGlobal::Region region) {
    if (!showRegion(region))
        return false;
    return region == EditorViewGlobal::Region::PianoRoll ? m_pianoRollView->focusEditor()
                                                         : m_paramEditorView->focusEditor();
}
