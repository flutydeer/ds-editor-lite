#include "WindowCaptionHost.h"
#include "TitleBarQuickView.h"
#include "UI/Quick/ScreenControlRaster.h"
#include "UI/Utils/EditorQmlEngine.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <QEvent>
#include <QQuickItem>

WindowCaptionHost::WindowCaptionHost(QWidget *parent)
    : QQuickWidget(&sharedEditorQmlEngine(), parent) {
    setObjectName(QStringLiteral("DialogTitleBarLabel"));
    setResizeMode(SizeRootObjectToView);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    registerScreenControls();
    setSource(QUrl(QStringLiteral("qrc:/ui/WindowCaption.qml")));
    auto *caption = rootObject();
    if (!caption)
        qFatal("The window caption could not be loaded");
    caption->setProperty("leadingInset", 0);
    caption->setProperty("trailingInset", 0);
    caption->setProperty("elide", Qt::ElideNone);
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
    return sizeHint();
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
    caption->setProperty("titleFont", font());
    caption->setProperty("ink", theme->semanticColor(QStringLiteral("text.emphasis")));
    caption->setProperty("surface", theme->semanticColor(QStringLiteral("surface.window")));
}
