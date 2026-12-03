#include "TaskView.h"
#include "ScreenControlRaster.h"

#include <lite/GUI/Utils/QuickWidgetOrigin.h>
#include <QEvent>
#include <QQmlEngine>
#include <QQuickItem>

TaskView::TaskView(const QUrl &source, QVariantMap initialProperties, QWidget *parent)
    : QQuickWidget(parent) {
    registerScreenControls();
    setResizeMode(SizeRootObjectToView);
    refreshAppearance();
    auto *appearance = static_cast<QObject *>(this);
    QQmlEngine::setObjectOwnership(appearance, QQmlEngine::CppOwnership);
    initialProperties.insert(QStringLiteral("appearance"), QVariant::fromValue(appearance));
    setInitialProperties(initialProperties);
    setSource(source);
    if (!rootObject())
        qFatal("Could not load the task view %s", qPrintable(source.toString()));

    observeQuickWidgetOrigin(*this, *rootObject(), [this](QPointF position) {
        if (m_origin != position) {
            m_origin = position;
            emit originChanged();
        }
    });
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &TaskView::refreshAppearance);
    initializeAnimation();
}

bool TaskView::event(QEvent *event) {
    const auto type = event->type();
    const auto handled = QQuickWidget::event(event);
    if (type == QEvent::FontChange)
        emit appearanceChanged();
    else if (type == QEvent::Show || type == QEvent::Hide)
        emit presentationChanged();
    return handled;
}

void TaskView::refreshAppearance() {
    const auto *theme = ThemeManager::instance();
    for (const auto *token : {"surface.window", "text.primary", "border.subtle",
                              "control.fill.hover", "control.foreground.disabled", "selection.fill",
                              "accent.default", "accent.hover", "status.info", "status.warning",
                              "status.error", "scrollbar.handle", "scrollbar.handleHover",
                              "scrollbar.handlePressed"}) {
        const auto key = QString::fromLatin1(token);
        m_colors.insert(key, theme->semanticColor(key));
    }
    setClearColor(m_colors.value(QStringLiteral("surface.window")).value<QColor>());
    emit appearanceChanged();
}
