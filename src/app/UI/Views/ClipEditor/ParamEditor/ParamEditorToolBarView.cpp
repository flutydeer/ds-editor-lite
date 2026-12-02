#include "ParamEditorToolBarView.h"

#include "ParameterControlPalette.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/Utils/ParamUtils.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <lite/GUI/Controls/ToolTipFilter.h>

#include <QEvent>
#include <QGuiApplication>
#include <QFontMetrics>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

namespace {
    bool validForeground(ParamInfo::Name name) {
        return name > ParamInfo::Pitch && name < ParamInfo::Unknown;
    }

    bool validBackground(ParamInfo::Name name) {
        return name >= ParamInfo::Expressiveness && name != ParamInfo::SpeakerMix &&
               name <= ParamInfo::Unknown;
    }

    int selectorWidth(const QStringList &names, const QFontMetrics &metrics) {
        int width = 0;
        for (const auto &name : names)
            width = std::max(width, metrics.boundingRect(name).width());
        return width + 46;
    }
}

ParamEditorToolBarView::ParamEditorToolBarView(QWidget *parent)
    : QQuickWidget(parent), m_foreground(appOptions->general()->defaultForegroundParam),
      m_background(appOptions->general()->defaultBackgroundParam), m_hint(new ToolTipFilter(this)) {
    setFixedHeight(ClipEditorGlobal::paramEditorToolBarHeight);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    installEditorQuickIcons(*engine());
    setInitialProperties({
        {"colors",      parameterControlPalette()},
        {"controlFont", font()                   }
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/ParameterToolbar.qml")));
    if (auto *strip = rootObject()) {
        observeQuickWidgetOrigin(
            *this, *strip, [strip](QPointF origin) { strip->setProperty("windowOrigin", origin); });
        connect(strip, SIGNAL(foregroundRequested(int)), this, SLOT(chooseForeground(int)));
        connect(strip, SIGNAL(backgroundRequested(int)), this, SLOT(chooseBackground(int)));
        connect(strip, SIGNAL(editModeRequested(int)), this, SLOT(chooseEditMode(int)));
        connect(strip, SIGNAL(swapRequested()), this, SLOT(swapParameters()));
        connect(strip, SIGNAL(previousRequested()), this, SIGNAL(previousKeyframe()));
        connect(strip, SIGNAL(nextRequested()), this, SIGNAL(nextKeyframe()));
        connect(strip, SIGNAL(bypassRequested()), this, SIGNAL(bypassDynamicMix()));
        connect(strip, SIGNAL(resumeRequested()), this, SIGNAL(resumeDynamicMix()));
        connect(strip, SIGNAL(stopRequested()), this, SIGNAL(stopDynamicMix()));
        connect(strip, SIGNAL(hintRequested(QString)), this, SLOT(showHint(QString)));
        connect(strip, SIGNAL(popupWindowAvailable(QQuickItem *)), this,
                SLOT(bindPopupWindow(QQuickItem *)));
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ParamEditorToolBarView::updateTheme);
    updateTheme();
    updateMetrics();
    refreshSelection();
}

void ParamEditorToolBarView::updateTheme() {
    const auto colors = parameterControlPalette();
    setClearColor(colors.value(QStringLiteral("surface.panel")).value<QColor>());
    if (auto *strip = rootObject())
        strip->setProperty("colors", colors);
}

void ParamEditorToolBarView::updateMetrics() {
    auto *strip = rootObject();
    if (!strip)
        return;
    auto names = paramUtils->names();
    names.removeFirst();
    auto background = names;
    background.removeLast();
    background.prepend(tr("(None)"));
    const auto metrics = fontMetrics();
    strip->setProperty("controlFont", font());
    strip->setProperty("foregroundNames", names);
    strip->setProperty("backgroundNames", background);
    strip->setProperty("foregroundWidth", selectorWidth(names, metrics));
    strip->setProperty("backgroundWidth", selectorWidth(background, metrics));
}

void ParamEditorToolBarView::refreshSelection() {
    if (!supportsEditMode(m_mode))
        setEditMode(ParamEditorEditMode::Draw);
    if (auto *strip = rootObject()) {
        strip->setProperty("foregroundIndex", static_cast<int>(m_foreground) - 1);
        strip->setProperty("backgroundIndex",
                           m_background == ParamInfo::Unknown ? 0 : int(m_background));
        QVariantList availableModes;
        for (const auto mode : {ParamEditorEditMode::Draw, ParamEditorEditMode::Erase,
                                ParamEditorEditMode::Trace, ParamEditorEditMode::Shape,
                                ParamEditorEditMode::Scale, ParamEditorEditMode::Anchor}) {
            if (supportsEditMode(mode))
                availableModes.append(static_cast<int>(mode));
        }
        strip->setProperty("availableModes", availableModes);
        strip->setProperty("modeIndex", static_cast<int>(m_mode));
        strip->setProperty("mixMode", m_foreground == ParamInfo::SpeakerMix);
    }
}

void ParamEditorToolBarView::setSpeakers(const QStringList &names, const QList<QColor> &colors) {
    if (auto *strip = rootObject()) {
        QVariantList speakers;
        for (qsizetype i = 0; i < std::min(names.size(), colors.size()); ++i)
            speakers.append(QVariantMap{
                {"name",  names[i] },
                {"color", colors[i]}
            });
        if (strip->property("speakers").toList() != speakers)
            strip->setProperty("speakers", speakers);
    }
}

void ParamEditorToolBarView::setSpeakerMixDynamicState(SpeakerMixDynamicUiState state) {
    if (auto *strip = rootObject()) {
        strip->setProperty("hasDynamic", state == SpeakerMixDynamicUiState::Active ||
                                             state == SpeakerMixDynamicUiState::Bypassed);
        strip->setProperty("bypassed", state == SpeakerMixDynamicUiState::Bypassed);
    }
}

bool ParamEditorToolBarView::supportsEditMode(ParamEditorEditMode mode) const {
    return isParamEditorEditModeVisible(mode, m_foreground);
}

bool ParamEditorToolBarView::setEditMode(ParamEditorEditMode mode) {
    if (!supportsEditMode(mode))
        return false;
    if (m_mode != mode) {
        m_mode = mode;
        if (auto *strip = rootObject())
            strip->setProperty("modeIndex", static_cast<int>(mode));
        emit editModeChanged(mode);
    }
    return true;
}

bool ParamEditorToolBarView::setForeground(ParamInfo::Name name) {
    if (!validForeground(name))
        return false;
    if (m_foreground != name) {
        m_foreground = name;
        refreshSelection();
        emit foregroundChanged(name);
    }
    return true;
}

bool ParamEditorToolBarView::setBackground(ParamInfo::Name name) {
    if (!validBackground(name))
        return false;
    if (m_background != name) {
        m_background = name;
        refreshSelection();
        emit backgroundChanged(name);
    }
    return true;
}

bool ParamEditorToolBarView::setParameterPair(ParamInfo::Name foregroundName,
                                              ParamInfo::Name backgroundName) {
    if (!validForeground(foregroundName) || !validBackground(backgroundName))
        return false;
    m_foreground = foregroundName;
    m_background = backgroundName;
    refreshSelection();
    emit foregroundChanged(foregroundName);
    emit backgroundChanged(backgroundName);
    return true;
}

bool ParamEditorToolBarView::swapParameters() {
    return m_foreground != ParamInfo::SpeakerMix && m_background != ParamInfo::Unknown &&
           setParameterPair(m_background, m_foreground);
}

void ParamEditorToolBarView::chooseForeground(int index) {
    setForeground(static_cast<ParamInfo::Name>(index + 1));
}

void ParamEditorToolBarView::chooseBackground(int index) {
    setBackground(index ? static_cast<ParamInfo::Name>(index) : ParamInfo::Unknown);
}

void ParamEditorToolBarView::chooseEditMode(int mode) {
    setEditMode(static_cast<ParamEditorEditMode>(mode));
}

void ParamEditorToolBarView::showHint(const QString &text) {
    m_hint->setHovered(false);
    if (!text.isEmpty()) {
        m_hint->setTitle(text);
        m_hint->setHovered(true);
    }
}

void ParamEditorToolBarView::bindPopupWindow(QQuickItem *content) {
    auto *popup = content ? content->window() : nullptr;
    if (popup && popup != quickWindow())
        connect(popup, &QWindow::visibleChanged, this,
                &ParamEditorToolBarView::popupVisibilityChanged, Qt::UniqueConnection);
}

void ParamEditorToolBarView::popupVisibilityChanged(bool visible) {
    if (visible)
        return;
    const QPointer<QWindow> popup(qobject_cast<QWindow *>(sender()));
    QTimer::singleShot(0, this, [this, popup] {
        // A list hosted by a render-control scene can leave keyboard focus in its hidden window.
        if (popup && !popup->isVisible() && QGuiApplication::focusWindow() == popup &&
            window()->isActiveWindow() && window()->windowHandle())
            window()->windowHandle()->requestActivate();
    });
}

void ParamEditorToolBarView::hideEvent(QHideEvent *event) {
    m_hint->setHovered(false);
    QQuickWidget::hideEvent(event);
}

void ParamEditorToolBarView::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        engine()->retranslate();
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange)
        updateMetrics();
}
