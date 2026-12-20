#include "TitleBarComboBox.h"

#include "ProjectPopupWindow.h"
#include "TitleBarSections.h"
#include "TitleBarItem.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Controls/ToolTipFilter.h>

#include <QFontMetrics>
#include <QGuiApplication>
#include <QQuickItem>
#include <QTimer>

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

}

TitleBarComboBox::TitleBarComboBox(QObject *parent)
    : QObject(parent), m_font(QGuiApplication::font()) {
    setObjectName("titleBarComboBox");
    installEditorQuickIcons(sharedEditorQmlEngine());
    m_item = createTitleBarItem(
        QUrl(QStringLiteral("qrc:/ui/ProjectTitle.qml")), *this,
        {{"controller", QVariant::fromValue(this)},
         {"textInset", TitleBarSections::titleTextInset}, {"arrowAreaWidth", kArrowAreaWidth}});
    m_item->setImplicitWidth(sizeHint().width());
    m_hint = new ToolTipFilter(m_item);
    m_popup = new ProjectPopupWindow(*this);
    connect(m_item, &QQuickItem::windowChanged, this, [this] {
        m_hint->setHovered(false);
        if (m_popup->isVisible())
            m_popup->dismiss(false);
    });
    connect(m_popup, &EditorPopupWindow::visibleChanged, this,
            &TitleBarComboBox::expandedChanged);
    connect(m_popup, &EditorPopupWindow::visibleChanged, this, [this] {
        if (m_popup->isVisible() || !QGuiApplication::mouseButtons().testFlag(Qt::LeftButton))
            return;
        // Dismissing by pressing the selector must not let the same press
        // toggle the popup straight back open.
        m_ignoreNextToggle = true;
        QTimer::singleShot(0, this, [this] { m_ignoreNextToggle = false; });
    });
}

TitleBarComboBox::~TitleBarComboBox() {
    if (m_popup->isVisible())
        m_popup->dismiss(false);
    delete m_item;
}

bool TitleBarComboBox::expanded() const {
    return m_popup && m_popup->isVisible();
}

void TitleBarComboBox::setTitle(const QString &title) {
    if (m_title == title)
        return;
    m_title = title;
    emit titleChanged();
    m_item->setImplicitWidth(sizeHint().width());
    m_hint->setTitle(title);
}

void TitleBarComboBox::setFont(const QFont &font) {
    if (m_font == font)
        return;
    m_font = font;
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
    if (m_ignoreNextToggle) {
        m_ignoreNextToggle = false;
        return;
    }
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
