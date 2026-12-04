#include "TitleBarComboBox.h"

#include "ProjectPopupWindow.h"
#include "TitleBarSections.h"
#include "TitleBarItem.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>
#include <lite/GUI/Theme/ThemeManager.h>

#include <QFontMetrics>
#include <QGuiApplication>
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

TitleBarComboBox::TitleBarComboBox(QObject *parent)
    : QObject(parent), m_font(QGuiApplication::font()) {
    setObjectName("titleBarComboBox");
    installEditorQuickIcons(sharedEditorQmlEngine());
    m_item = createTitleBarItem(
        QUrl(QStringLiteral("qrc:/ui/ProjectTitle.qml")), *this,
        {{"colors", titleColors()}, {"labelFont", font()},
         {"textInset", TitleBarSections::titleTextInset}, {"arrowAreaWidth", kArrowAreaWidth}});
    m_item->setImplicitWidth(sizeHint().width());
    m_hint = new ToolTipFilter(m_item);
    m_popup = new ProjectPopupWindow(*this);
    connect(m_item, &QQuickItem::windowChanged, this, [this] {
        m_hint->setHovered(false);
        if (m_popup->isVisible())
            m_popup->dismiss(false);
    });
    connect(m_item, SIGNAL(menuRequested(bool)), this, SLOT(togglePopup(bool)));
    connect(m_item, SIGNAL(titleHovered(bool)), this, SLOT(showTitleHint(bool)));
    connect(m_popup, &QWindow::visibleChanged, m_item, [this](bool visible) {
        m_item->setProperty("expanded", visible);
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, m_item, [this] {
        m_item->setProperty("colors", titleColors());
    });
}

TitleBarComboBox::~TitleBarComboBox() {
    if (m_popup->isVisible())
        m_popup->dismiss(false);
}

void TitleBarComboBox::setTitle(const QString &title) {
    if (m_title == title)
        return;
    m_title = title;
    m_item->setProperty("title", title);
    m_item->setImplicitWidth(sizeHint().width());
    m_hint->setTitle(title);
}

void TitleBarComboBox::setFont(const QFont &font) {
    if (m_font == font)
        return;
    m_font = font;
    m_item->setProperty("labelFont", font);
    m_item->setImplicitWidth(sizeHint().width());
    emit fontChanged();
}

ProjectPopupWindow *TitleBarComboBox::popupWindow() const {
    return m_popup;
}

QString TitleBarComboBox::visibleTitle() const {
    const int textWidth = qFloor(m_item->width()) - TitleBarSections::titleTextInset -
                          kArrowAreaWidth;
    if (textWidth <= 0)
        return {};
    return QFontMetrics(font()).elidedText(m_title, Qt::ElideRight, textWidth);
}

QSize TitleBarComboBox::sizeHint() const {
    const auto text = m_title.isEmpty() ? QStringLiteral(" ") : m_title;
    return {preferredWidthForText(QFontMetrics(font()), text), kComboHeight};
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
    if (control && control->window())
        m_hint->setHovered(hovered && !m_title.isEmpty() && !m_popup->isVisible(), m_item);
}
