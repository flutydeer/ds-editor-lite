#include "TitleBarComboBox.h"

#include "ProjectPopupWindow.h"
#include "TitleBarSections.h"
#include "TitleBarQuickView.h"
#include "UI/Utils/EditorQmlEngine.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QEvent>
#include <QQuickItem>

namespace {

    constexpr int kComboHeight = 28;
    // The selector shows the project identity, but it is only one section of
    // the title bar. Its preferred width follows the title inside this range,
    // MainTitleBar caps it so it gives way before the menu bar has to collapse
    // any menu, and the text elides instead of running under the arrow.
    constexpr int kMinComboWidth = 80;
    constexpr int kMaxComboWidth = 360;
    constexpr int kTextArrowSpacing = 12;
    constexpr int kArrowAreaWidth = 28;
    constexpr int kArrowIconSize = 16;

    int preferredWidthForText(const QFontMetrics &metrics, const QString &text) {
        const int textWidth = metrics.horizontalAdvance(text) + TitleBarSections::titleTextInset +
                              kTextArrowSpacing + kArrowIconSize +
                              (kArrowAreaWidth - kArrowIconSize) / 2;
        return qBound(kMinComboWidth, textWidth, kMaxComboWidth);
    }

    QVariantMap titleColors() {
        const auto *theme = ThemeManager::instance();
        return {
            {"surface", theme->semanticColor(QStringLiteral("surface.window"))},
            {"ink", theme->semanticColor(QStringLiteral("control.foreground.default"))},
            {"hover", theme->semanticColor(QStringLiteral("control.fill.default"))},
            {"pressed", theme->semanticColor(QStringLiteral("control.fill.hover"))},
            {"focus", theme->semanticColor(QStringLiteral("control.border.focus"))}
        };
    }
}

TitleBarComboBox::TitleBarComboBox(QWidget *parent)
    : QQuickWidget(&sharedEditorQmlEngine(), parent) {
    setObjectName("titleBarComboBox");
    setFixedHeight(kComboHeight);
    setMinimumWidth(kMinComboWidth);
    setMaximumWidth(kMaxComboWidth);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setFocusPolicy(Qt::NoFocus);
    setResizeMode(QQuickWidget::SizeRootObjectToView);
    installEditorQuickIcons(*engine());
    setInitialProperties({
        {"colors", titleColors()}, {"labelFont", font()},
        {"textInset", TitleBarSections::titleTextInset}, {"arrowAreaWidth", kArrowAreaWidth}
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/ProjectTitle.qml")));
    m_hint = new ToolTipFilter(this);
    m_popup = new ProjectPopupWindow(*this);
    if (auto *control = rootObject()) {
        TitleBarQuickView::addWidgetBackground(*this, *control);
        connect(control, &QQuickItem::windowChanged, this, [this] {
            m_hint->setHovered(false);
            if (m_popup->isVisible())
                m_popup->dismiss(false);
        });
        connect(control, SIGNAL(menuRequested(bool)), this, SLOT(togglePopup(bool)));
        connect(control, SIGNAL(titleHovered(bool)), this, SLOT(showTitleHint(bool)));
        connect(m_popup, &QWindow::visibleChanged, control, [control](bool visible) {
            control->setProperty("expanded", visible);
        });
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, control, [control] {
            control->setProperty("colors", titleColors());
        });
    }
}

TitleBarComboBox::~TitleBarComboBox() {
    if (m_popup->isVisible())
        m_popup->dismiss(false);
}

void TitleBarComboBox::setTitle(const QString &title) {
    if (m_title == title)
        return;
    m_title = title;
    if (auto *control = rootObject())
        control->setProperty("title", title);
    // The visible text is elided once the bar squeezes the selector, so the
    // tooltip is the place that always carries the complete project name.
    setToolTip(title);
    updateGeometry();
}

ProjectPopupWindow *TitleBarComboBox::popupWindow() const {
    return m_popup;
}

QString TitleBarComboBox::visibleTitle() const {
    const int textWidth = width() - TitleBarSections::titleTextInset - kArrowAreaWidth;
    if (textWidth <= 0)
        return {};
    return fontMetrics().elidedText(m_title, Qt::ElideRight, textWidth);
}

QSize TitleBarComboBox::sizeHint() const {
    const auto text = m_title.isEmpty() ? QStringLiteral(" ") : m_title;
    return {preferredWidthForText(fontMetrics(), text), kComboHeight};
}

QSize TitleBarComboBox::minimumSizeHint() const {
    return {kMinComboWidth, kComboHeight};
}

void TitleBarComboBox::showPopup(bool keyboard) {
    m_hint->setHovered(false);
    if (auto *control = rootObject(); control && control->isEnabled())
        m_popup->showAt(*control, keyboard);
}

void TitleBarComboBox::hidePopup() {
    if (m_popup->isVisible())
        m_popup->dismiss();
}

void TitleBarComboBox::togglePopup(bool keyboard) {
    if (m_popup->isVisible())
        hidePopup();
    else
        showPopup(keyboard);
}

void TitleBarComboBox::showTitleHint(bool hovered) {
    const auto *control = rootObject();
    if (control && control->window() && control->window() != quickWindow())
        m_hint->setHovered(hovered && !m_title.isEmpty() && !m_popup->isVisible());
}

void TitleBarComboBox::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (auto *control = rootObject()) {
        if (event->type() == QEvent::FontChange) {
            control->setProperty("labelFont", font());
            updateGeometry();
        } else if (event->type() == QEvent::EnabledChange) {
            control->setEnabled(isEnabled());
        }
    }
}
