#include "ParamEditorToolBarView.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include "../QuickSlotLayout.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/Utils/ParamUtils.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Utils/QuickItemCoordinates.h>
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/SystemUtils.h>

#include <QEvent>
#include <QApplication>
#include <QGuiApplication>
#include <QFontMetrics>
#include <QMetaEnum>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTextLayout>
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

    bool usesNativePopupBorder() {
#ifdef Q_OS_WIN
        return SystemUtils::isWindows11() &&
               QGuiApplication::platformName() == QStringLiteral("windows") &&
               ThemeManager::instance()->colorType() != ThemeManager::ThemeColorType::Light;
#else
        return false;
#endif
    }

    void applyPopupTheme(QWindow &window) {
        if (auto *popup = qobject_cast<QQuickWindow *>(&window)) {
            const auto surface =
                ThemeManager::instance()->semanticColor(ThemeToken::SurfacePopup);
            popup->setColor(usesNativePopupBorder() && surface.alpha() == 255
                                ? surface
                                : QColor(Qt::transparent));
        }
        WindowFrameUtils::applyPopupEffects(window);
    }
}

ParamEditorToolBarView::ParamEditorToolBarView(QObject *parent)
    : QObject(parent), m_foreground(appOptions->general()->defaultForegroundParam),
      m_background(appOptions->general()->defaultBackgroundParam), m_hint(new ToolTipFilter(this)) {
    auto &engine = sharedEditorQmlEngine();
    installEditorQuickIcons(engine);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/ui/ParameterToolbar.qml")));
    updateTheme();
    updateMetrics();
    m_strip = qobject_cast<QQuickItem *>(component.createWithInitialProperties(
        {{"controller", QVariant::fromValue(this)}}));
    if (auto *strip = m_strip) {
        strip->setParent(this);
        connect(strip, &QQuickItem::visibleChanged, this, [this, strip] {
            if (!strip->isVisible())
                m_hint->setHovered(false);
        });
    } else {
        qFatal("%s", qPrintable(component.errorString()));
    }
    qGuiApp->installEventFilter(this);
    connect(&engine, &EditorQmlEngine::languageChanged, this,
            &ParamEditorToolBarView::updateMetrics);
    connect(&engine, &EditorQmlEngine::interfaceFontChanged, this,
            &ParamEditorToolBarView::updateMetrics);
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ParamEditorToolBarView::updateTheme);
    refreshSelection();
}

void ParamEditorToolBarView::attachQuickPresentation(QQuickItem *slot) {
    fillQuickSlot(*m_strip, *slot);
}

QWindow *ParamEditorToolBarView::popupOwner() const {
    return quickItemWindow(m_strip);
}

ParamEditorToolBarView::~ParamEditorToolBarView() {
    if (auto *strip = m_strip)
        disconnect(strip, nullptr, this, nullptr);
    if (m_openPopup) {
        disconnect(m_openPopup, nullptr, this, nullptr);
        m_openPopup->hide();
    }
    delete m_strip;
}

void ParamEditorToolBarView::updateTheme() {
    if (m_openPopup) {
        applyPopupTheme(*m_openPopup);
        emit popupStyleChanged();
    }
}

void ParamEditorToolBarView::updateMetrics() {
    auto names = paramUtils->names();
    names.removeFirst();
    auto background = names;
    background.removeLast();
    background.prepend(tr("(None)"));
    const auto font = QGuiApplication::font();
    const QFontMetrics metrics(font);
    m_font = font;
    m_foregroundNames = names;
    m_backgroundNames = background;
    m_foregroundWidth = selectorWidth(names, metrics);
    m_backgroundWidth = selectorWidth(background, metrics);
    const auto sample = names.value(0);
    m_choiceMetrics = PopupWindowStyle::choiceMetrics(font, sample);
    QTextLayout text(sample, font);
    text.beginLayout();
    if (auto line = text.createLine(); line.isValid())
        line.setLineWidth(std::max(1, metrics.horizontalAdvance(sample)));
    text.endLayout();
    const auto textHeight = text.boundingRect().size().toSize().height();
    m_optionTextTop = (m_choiceMetrics.rowHeight - textHeight) / 2;
    emit metricsChanged();
}

bool ParamEditorToolBarView::systemPopupBorder() const {
#ifdef Q_OS_WIN
    return SystemUtils::isWindows11();
#else
    return false;
#endif
}

QList<int> ParamEditorToolBarView::availableModes() const {
    const auto meta = QMetaEnum::fromType<ParamEditorEditMode>();
    QList<int> modes;
    for (int i = 0; i < meta.keyCount(); ++i) {
        const int mode = meta.value(i);
        if (supportsEditMode(static_cast<ParamEditorEditMode>(mode)))
            modes.append(mode);
    }
    return modes;
}

void ParamEditorToolBarView::refreshSelection() {
    if (!supportsEditMode(m_mode))
        setEditMode(ParamEditorEditMode::Draw);
    else
        emit selectionChanged();
}

void ParamEditorToolBarView::setSpeakers(const QStringList &names, const QList<QColor> &colors) {
    QList<SpeakerLabel> speakers;
    for (qsizetype i = 0; i < std::min(names.size(), colors.size()); ++i)
        speakers.append(SpeakerLabel{names[i], colors[i]});
    if (speakers != m_speakers) {
        m_speakers = std::move(speakers);
        emit speakersChanged();
    }
}

bool ParamEditorToolBarView::hasDynamic() const {
    return m_mixState == SpeakerMixDynamicUiState::Active || bypassed();
}

void ParamEditorToolBarView::setSpeakerMixDynamicState(SpeakerMixDynamicUiState state) {
    if (m_mixState != state) {
        m_mixState = state;
        emit mixStateChanged();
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
        emit selectionChanged();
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
    setForeground(static_cast<ParamInfo::Name>(index + int(ParamInfo::Expressiveness)));
}

void ParamEditorToolBarView::chooseBackground(int index) {
    setBackground(index ? static_cast<ParamInfo::Name>(index) : ParamInfo::Unknown);
}

void ParamEditorToolBarView::chooseEditMode(int mode) {
    setEditMode(static_cast<ParamEditorEditMode>(mode));
}

void ParamEditorToolBarView::bindPopupWindow(QQuickItem *content) {
    auto *popup = content ? content->window() : nullptr;
    if (!popup || !m_strip || popup == m_strip->window())
        return;
    if (!popup->handle()) {
        auto flags = popup->flags() | Qt::WindowDoesNotAcceptFocus;
        // The offscreen backend activates every newly shown window except tooltips.
        if (QGuiApplication::platformName() == QStringLiteral("offscreen"))
            flags = (flags & ~Qt::WindowType_Mask) | Qt::ToolTip;
        popup->setFlags(flags);
    }
#ifdef Q_OS_WIN
    const auto surface = ThemeManager::instance()->semanticColor(ThemeToken::SurfacePopup);
    if (!popup->handle() && surface.alpha() == 255 && usesNativePopupBorder()) {
        popup->setColor(surface);
        auto format = popup->format();
        format.setAlphaBufferSize(0);
        popup->setFormat(format);
    }
#endif
    connect(popup, &QWindow::visibleChanged, this, &ParamEditorToolBarView::popupVisibilityChanged,
            Qt::UniqueConnection);
}

void ParamEditorToolBarView::openSelectorPopup(QQuickItem *selector) {
    // The field owns keyboard navigation while its separate list window handles the pointer.
    if (auto *owner = popupOwner(); owner && QGuiApplication::focusWindow() != owner)
        owner->requestActivate();
    if (!selector->hasActiveFocus())
        selector->forceActiveFocus(Qt::PopupFocusReason);
}

void ParamEditorToolBarView::showHint(const QString &text, QQuickItem *source) {
    m_hint->updateHint(text, source);
}

void ParamEditorToolBarView::popupVisibilityChanged(bool visible) {
    const QPointer<QWindow> popup(qobject_cast<QWindow *>(sender()));
    if (visible) {
        m_openPopup = popup;
        QTimer::singleShot(0, this, [popup] {
            if (popup && popup->isVisible())
                applyPopupTheme(*popup);
        });
        return;
    }
    if (m_openPopup == popup) {
        m_openPopup.clear();
    }
    QTimer::singleShot(0, this, [this, popup] {
        // A list hosted by a render-control scene can leave keyboard focus in its hidden window.
        if (auto *owner = popupOwner();
            popup && !popup->isVisible() && QGuiApplication::focusWindow() == popup && owner)
            owner->requestActivate();
    });
}

bool ParamEditorToolBarView::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qGuiApp && event->type() == QEvent::ApplicationPaletteChange)
        updateMetrics();
    return QObject::eventFilter(watched, event);
}
