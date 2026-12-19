#pragma once

#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "QuickItems.h"
#include "WindowDialogs.h"
#include <QQuickItem>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace SpeakerMixInput {
    inline QQuickWindow *prompt(SpeakerMixDialog &dialog) {
        return dialog.findChild<QQuickWindow *>(QStringLiteral("mixPrompt"),
                                               Qt::FindDirectChildrenOnly);
    }

    inline QQuickItem *item(SpeakerMixDialog &dialog, const QString &name) {
        const auto matches = [&name](const QQuickItem *item) { return item->objectName() == name; };
        if (auto *control = TestSupport::findQuickItem(dialog.contentItem(), matches))
            return control;
        if (auto *control = dialog.findChild<QQuickItem *>(name); control && control->window())
            return control;
        auto *window = prompt(dialog);
        return window && window->isVisible()
            ? TestSupport::findQuickItem(window->contentItem(), matches) : nullptr;
    }

    inline void click(SpeakerMixDialog &dialog, const QString &name) {
        QQuickItem *target = nullptr;
        QTRY_VERIFY((target = item(dialog, name)) && target->isVisible() && target->isEnabled());
        QPoint position;
        QTRY_VERIFY(([&] {
            position = target->mapToScene(target->boundingRect().center()).toPoint();
            return QRect(QPoint{}, target->window()->size()).contains(position);
        })());
        QTest::mouseClick(target->window(), Qt::LeftButton, {}, position);
    }

    inline bool complete(SpeakerMixDialog &dialog, bool accept) {
        auto label = accept ? OKCancelDialog::tr("&OK") : OKCancelDialog::tr("&Cancel");
        return TestSupport::clickDialogButton(dialog, label.remove(u'&'));
    }
}
