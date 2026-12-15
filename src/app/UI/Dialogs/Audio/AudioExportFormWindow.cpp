#include "AudioExportFormWindow.h"

#include <lite/GUI/Theme/ThemeManager.h>
#include "UI/Utils/QuickIconSource.h"
#include <QEvent>
#include <QQuickItem>
#include <QtMath>

namespace Audio::Internal {
    QQuickItem *AudioExportFormWindow::setExportFormSource(const QUrl &source,
                                                         QVariantMap properties) {
        properties.insert("dialog", QVariant::fromValue(this));
        connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
            &AudioExportFormWindow::warningIconChanged, Qt::UniqueConnection);
        return setFormSource(source, properties);
    }

    void AudioExportFormWindow::updateMinimumFormHeight() {
        setMinimumHeight(chromeHeight() + contentMinimum().height());
    }

    QUrl AudioExportFormWindow::warningIcon() const {
        return dialogIconSource(DialogIcon::Warning, 16, devicePixelRatio());
    }

    bool AudioExportFormWindow::event(QEvent *event) {
        if (event->type() == QEvent::DevicePixelRatioChange && formItem())
            emit warningIconChanged();
        return QuickFormDialog::event(event);
    }
}
