#include "WindowCaptionHost.h"
#include "TitleBarQuickView.h"
#include "TitleBarSections.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QEvent>
#include <QQuickItem>

WindowCaptionHost::WindowCaptionHost(Role role, QWidget *parent)
    : QQuickWidget(&sharedEditorQmlEngine(), parent), m_role(role) {
    const bool panel = role == Role::DetachedPanel;
    setObjectName(panel ? QStringLiteral("detachedWindowCaption")
                        : QStringLiteral("DialogTitleBarLabel"));
    setResizeMode(SizeRootObjectToView);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(panel ? QSizePolicy::Ignored : QSizePolicy::Preferred, QSizePolicy::Preferred);
    if (panel)
        setMinimumWidth(88);
    registerScreenControls();
    setSource(QUrl(QStringLiteral("qrc:/ui/WindowCaption.qml")));
    auto *caption = rootObject();
    if (!caption)
        qFatal("The window caption could not be loaded");
    caption->setProperty("documentCaption", panel);
    caption->setProperty("leadingInset", panel ? TitleBarSections::titleTextInset : 0);
    caption->setProperty("trailingInset", panel ? 6 : 0);
    caption->setProperty("elide", panel ? Qt::ElideRight : Qt::ElideNone);
    setTitle(parent->window()->windowTitle());
    updateAppearance();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &WindowCaptionHost::updateAppearance);
    TitleBarQuickView::addWidgetBackground(*this, *caption);
}

void WindowCaptionHost::setTitle(const QString &text) {
    rootObject()->setProperty("title", text);
    updateGeometry();
}

QSize WindowCaptionHost::sizeHint() const {
    auto *caption = rootObject();
    return caption ? fontMetrics().size(Qt::TextSingleLine, caption->property("title").toString())
                   : QSize{};
}

QSize WindowCaptionHost::minimumSizeHint() const {
    return m_role == Role::Dialog ? sizeHint() : QQuickWidget::minimumSizeHint();
}

void WindowCaptionHost::changeEvent(QEvent *event) {
    QQuickWidget::changeEvent(event);
    if (rootObject() &&
        (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange))
        updateAppearance();
}

void WindowCaptionHost::updateAppearance() {
    auto *caption = rootObject();
    const auto *theme = ThemeManager::instance();
    const auto ink = m_role == Role::Dialog ? QStringLiteral("text.emphasis")
                                            : QStringLiteral("text.primary");
    caption->setProperty("titleFont", font());
    caption->setProperty("ink", theme->semanticColor(ink));
    caption->setProperty("surface", theme->semanticColor(QStringLiteral("surface.window")));
}
