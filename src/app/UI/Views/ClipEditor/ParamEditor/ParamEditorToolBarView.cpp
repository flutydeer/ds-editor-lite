#include "ParamEditorToolBarView.h"

#include "ParameterControlPalette.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/Utils/ParamUtils.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "UI/Utils/QuickWidgetPresentation.h"
#include "UI/Views/ClipEditor/ClipEditorGlobal.h"
#include "UI/Views/Common/EditorInputSurface.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/SystemUtils.h>

#include <QEvent>
#include <QGuiApplication>
#include <QPainter>
#include <QFontMetrics>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyleOptionViewItem>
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
                ThemeManager::instance()->semanticColor(QStringLiteral("surface.popup"));
            popup->setColor(usesNativePopupBorder() && surface.alpha() == 255
                                ? surface
                                : QColor(Qt::transparent));
        }
        WindowFrameUtils::applyPopupEffects(window);
    }
}

ParamEditorToolBarView::ParamEditorToolBarView(QWidget *parent)
    : QQuickWidget(parent), m_foreground(appOptions->general()->defaultForegroundParam),
      m_background(appOptions->general()->defaultBackgroundParam), m_hint(new ToolTipFilter(this)) {
    setFixedHeight(ClipEditorGlobal::paramEditorToolBarHeight);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    setFocusPolicy(Qt::StrongFocus);
    installEditorQuickIcons(*engine());
    QQmlComponent component(engine(), QUrl(QStringLiteral("qrc:/ui/ParameterToolbar.qml")));
    m_strip = qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"colors",      parameterControlPalette()},
        {"controlFont", font()                   }
    }));
    if (auto *strip = m_strip) {
        m_presentation = new QuickWidgetPresentation(*this, *strip);
        observeQuickWidgetOrigin(*this, *strip, [this, strip](QPointF origin) {
            if (!m_presentation->isExternal())
                strip->setProperty("renderOrigin", origin);
        });
        connect(strip, &QQuickItem::windowChanged, this, [this, strip] {
            if (m_openSelector) {
                if (auto *popup = m_openSelector->property("popup").value<QObject *>())
                    QMetaObject::invokeMethod(popup, "close");
            }
            const bool external = m_presentation->isExternal();
            strip->setProperty("renderOrigin", external ? quickRenderWindowOffset(*strip)
                                                       : mapTo(window(), QPointF()));
            strip->setProperty("externalScene", external);
        });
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
        connect(strip, SIGNAL(popupOpening(QQuickItem *)), this,
                SLOT(openSelectorPopup(QQuickItem *)));
    } else {
        qWarning() << component.errors();
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &ParamEditorToolBarView::updateTheme);
    updateTheme();
    updateMetrics();
    refreshSelection();
}

void ParamEditorToolBarView::attachQuickPresentation(QQuickItem *slot) {
    if (m_presentation) {
        m_hint->setHovered(false);
        m_presentation->attach(slot);
    }
}

QWindow *ParamEditorToolBarView::popupOwner() const {
    return m_strip && m_presentation->isExternal()
               ? EditorInputSurface(m_strip).renderWindow()
               : window()->windowHandle();
}

ParamEditorToolBarView::~ParamEditorToolBarView() {
    if (auto *strip = m_strip)
        disconnect(strip, nullptr, this, nullptr);
    if (m_openPopup) {
        disconnect(m_openPopup, nullptr, this, nullptr);
        m_openPopup->hide();
    }
}

void ParamEditorToolBarView::updateTheme() {
    const auto colors = parameterControlPalette();
    setClearColor(colors.value(QStringLiteral("surface.panel")).value<QColor>());
    if (auto *strip = m_strip)
        strip->setProperty("colors", colors);
    if (m_openPopup) {
        applyPopupTheme(*m_openPopup);
        if (m_openSelector)
            placeSelectorPopup(m_openSelector);
    }
}

void ParamEditorToolBarView::updateMetrics() {
    auto *strip = m_strip;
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
    QStyleOptionViewItem row;
    row.initFrom(this);
    row.features = QStyleOptionViewItem::HasDisplay;
    row.text = names.value(0);
    row.font = font();
    row.fontMetrics = metrics;
    const int rowHeight =
        8 + style()->sizeFromContents(QStyle::CT_ItemViewItem, &row, {}, this).height();
    QTextLayout text(row.text, font());
    text.beginLayout();
    if (auto line = text.createLine(); line.isValid())
        line.setLineWidth(std::max(1, metrics.horizontalAdvance(row.text)));
    text.endLayout();
    strip->setProperty("optionHeight", rowHeight);
    strip->setProperty("optionTextTop",
                       (rowHeight - text.boundingRect().size().toSize().height()) / 2);
    strip->setProperty("optionPadding",
                       5 + style()->pixelMetric(QStyle::PM_FocusFrameHMargin, &row, this));
#ifdef Q_OS_WIN
    strip->setProperty("systemPopupBorder", SystemUtils::isWindows11());
#endif
    if (m_openSelector && m_openPopup)
        placeSelectorPopup(m_openSelector);
}

void ParamEditorToolBarView::refreshSelection() {
    if (!supportsEditMode(m_mode))
        setEditMode(ParamEditorEditMode::Draw);
    if (auto *strip = m_strip) {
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
    if (auto *strip = m_strip) {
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
    if (auto *strip = m_strip) {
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
        if (auto *strip = m_strip)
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
        m_hint->setHovered(true, m_presentation && m_presentation->isExternal() ? m_strip
                                                                               : nullptr);
    }
}

void ParamEditorToolBarView::bindPopupWindow(QQuickItem *content) {
    auto *popup = content ? content->window() : nullptr;
    if (!popup || !m_strip || popup == m_strip->window())
        return;
#ifdef Q_OS_WIN
    const auto surface = ThemeManager::instance()->semanticColor(QStringLiteral("surface.popup"));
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
    if (!m_presentation->isExternal() && !hasFocus())
        setFocus(Qt::PopupFocusReason);
    if (!selector->hasActiveFocus())
        selector->forceActiveFocus(Qt::PopupFocusReason);
    placeSelectorPopup(selector);
}

void ParamEditorToolBarView::placeSelectorPopup(QQuickItem *selector) {
    auto *popup = selector->property("popup").value<QObject *>();
    const auto global = [this, selector](QPointF point) {
        return m_presentation->isExternal() ? selector->mapToGlobal(point)
                                            : mapToGlobal(selector->mapToScene(point));
    };
    const auto field = global({}).toPoint();
    const auto center = global(selector->boundingRect().center()).toPoint();
    const auto *display = QGuiApplication::screenAt(center);
    if (!display) {
        if (auto *owner = popupOwner())
            display = owner->screen();
        else
            display = screen();
    }
    if (!popup || !display)
        return;
    m_openSelector = selector;
    const auto screen = display->availableGeometry();
    if (screen.isEmpty())
        return;
    const int width = std::min(qRound(selector->width()), screen.width());
    const int row = m_strip->property("optionHeight").toInt();
    const int frame = 2 * qRound(popup->property("padding").toReal());
    int height = std::min(selector->property("count").toInt() * row + frame, screen.height());
    const auto fieldHeight = qRound(selector->height());
    QStyleOptionComboBox styleOption;
    styleOption.initFrom(this);
    const bool alignSelection = style()->styleHint(QStyle::SH_ComboBox_Popup, &styleOption, this);
    int top = field.y();
    if (alignSelection) {
        top -= selector->property("currentIndex").toInt() * row;
    } else {
        const int below = std::max(0, screen.bottom() + 1 - (field.y() + fieldHeight - 1));
        const int above = std::max(0, field.y() + 1 - screen.top());
        if (height <= below || (above < height && below >= above)) {
            height = std::min(height, below);
            top += fieldHeight - 1;
        } else {
            height = std::min(height, above);
            top += 1 - height;
        }
    }
    const int left = std::clamp(field.x(), screen.left(), screen.right() - width + 1);
    top = std::clamp(top, screen.top(), screen.bottom() - height + 1);
    const auto offset = QPointF(left, top) - selector->mapToGlobal(QPointF());
    popup->setProperty("x", offset.x());
    popup->setProperty("y", offset.y());
    popup->setProperty("width", width);
    popup->setProperty("height", height);
    if (auto *background = popup->property("background").value<QQuickItem *>()) {
        QImage backdrop;
        if (alignSelection && width && height) {
            const auto dpr = qreal(float(display->devicePixelRatio()));
            backdrop = QImage(QSize(width, height) * dpr, QImage::Format_ARGB32_Premultiplied);
            backdrop.setDevicePixelRatio(dpr);
            backdrop.fill(Qt::transparent);
            QStyleOption option;
            option.initFrom(this);
            option.rect = QRect(0, 0, width, height);
            QPainter painter(&backdrop);
            style()->drawPrimitive(QStyle::PE_PanelMenu, &option, &painter, this);
        }
        background->setProperty("backdrop", backdrop);
    }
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
        m_openSelector.clear();
    }
    QTimer::singleShot(0, this, [this, popup] {
        // A list hosted by a render-control scene can leave keyboard focus in its hidden window.
        if (auto *owner = popupOwner();
            popup && !popup->isVisible() && QGuiApplication::focusWindow() == popup && owner)
            owner->requestActivate();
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
    if (event->type() == QEvent::LanguageChange || event->type() == QEvent::FontChange ||
        event->type() == QEvent::StyleChange || event->type() == QEvent::DevicePixelRatioChange)
        updateMetrics();
}
