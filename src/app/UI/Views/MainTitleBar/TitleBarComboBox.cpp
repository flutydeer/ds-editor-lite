#include "TitleBarComboBox.h"

#include "FilePopupWidget.h"
#include "TitleBarSections.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QCursor>
#include <QEvent>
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
            {"pressed", theme->semanticColor(QStringLiteral("control.fill.hover"))}
        };
    }
}

TitleBarComboBox::TitleBarComboBox(QWidget *parent) : QQuickWidget(parent) {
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
    if (auto *control = rootObject()) {
        addQuickWidgetBackground(*this, *control, [control](QPointF origin) {
            control->setProperty("windowOrigin", origin);
        });
        connect(control, SIGNAL(menuRequested()), this, SLOT(togglePopup()));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, control, [control] {
            control->setProperty("colors", titleColors());
        });
    }
    m_popup = new FilePopupWidget(this);
    m_popup->installEventFilter(this);
}

TitleBarComboBox::~TitleBarComboBox() = default;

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

FilePopupWidget *TitleBarComboBox::popupWidget() const {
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

void TitleBarComboBox::showPopup() {
    if (m_ignoreNextShow) {
        m_ignoreNextShow = false;
        setPopupVisible(false);
        return;
    }

    if (m_popup->isVisible())
        return;

    setPopupVisible(true);
    m_popup->showAt(mapToGlobal(QPoint(0, height())));
}

void TitleBarComboBox::hidePopup() {
    if (m_popup->isVisible())
        m_popup->close();
    setPopupVisible(false);
}

void TitleBarComboBox::togglePopup() {
    if (m_popup->isVisible()) {
        m_hidingPopupFromCombo = true;
        hidePopup();
        m_hidingPopupFromCombo = false;
    } else {
        showPopup();
    }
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

bool TitleBarComboBox::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_popup && (event->type() == QEvent::Hide || event->type() == QEvent::Close)) {
        if (!m_hidingPopupFromCombo && (QGuiApplication::mouseButtons() & Qt::LeftButton) &&
            rect().contains(mapFromGlobal(QCursor::pos())))
            m_ignoreNextShow = true;
        setPopupVisible(false);
    }
    return QQuickWidget::eventFilter(watched, event);
}

void TitleBarComboBox::setPopupVisible(bool visible) {
    if (auto *control = rootObject())
        control->setProperty("expanded", visible);
}
