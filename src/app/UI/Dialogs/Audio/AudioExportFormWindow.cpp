#include "AudioExportFormWindow.h"

#include "UI/Quick/TaskAppearance.h"
#include "UI/Utils/QuickIconSource.h"
#include <QApplication>
#include <QEvent>
#include <QQuickItem>
#include <QStyle>
#include <QtMath>

namespace Audio::Internal {
    QQuickItem *AudioExportFormWindow::setExportFormSource(const QUrl &source,
                                                         QVariantMap properties) {
        auto *appearance = new TaskAppearance(*this);
        properties.insert({{"warningIcon", warningIcon()},
                           {"motionDuration", appearance->motionDuration()}});
        auto *form = setFormSource(source, properties);
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, form, [this, form] {
            form->setProperty("warningIcon", warningIcon());
        });
        connect(appearance, &TaskAppearance::motionChanged, form, [form, appearance] {
            form->setProperty("motionDuration", appearance->motionDuration());
        });
        return form;
    }

    void AudioExportFormWindow::updateMinimumFormHeight() {
        const int contentHeight = qCeil(formItem()->property("minimumContentHeight").toReal());
        setMinimumHeight(chromeHeight() + contentHeight);
    }

    QUrl AudioExportFormWindow::warningIcon() const {
        const auto icon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxWarning);
        return QUrl(quickIconSource(icon, QSize(16, 16), devicePixelRatio(), QIcon::Normal));
    }

    bool AudioExportFormWindow::event(QEvent *event) {
        if (event->type() == QEvent::DevicePixelRatioChange && formItem())
            formItem()->setProperty("warningIcon", warningIcon());
        return QuickFormDialog::event(event);
    }
}
