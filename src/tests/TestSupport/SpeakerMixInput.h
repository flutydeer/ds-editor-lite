#pragma once

#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include <QQuickItem>
#include <QQuickWidget>
#include <QQuickWindow>
#include <QtTest/QTest>

namespace SpeakerMixInput {
    inline QQuickWidget *view(SpeakerMixDialog &dialog) {
        return dialog.findChild<QQuickWidget *>(QStringLiteral("speakerMixForm"));
    }

    inline QQuickItem *find(QQuickItem *root, const QString &name) {
        if (!root || root->objectName() == name)
            return root;
        for (auto *child : root->childItems()) {
            if (auto *match = find(child, name))
                return match;
        }
        return nullptr;
    }

    inline QQuickWindow *prompt(SpeakerMixDialog &dialog) {
        auto *host = view(dialog);
        return host && host->rootObject()
                   ? qobject_cast<QQuickWindow *>(
                         host->rootObject()->property("activePrompt").value<QObject *>())
                   : nullptr;
    }

    inline QQuickItem *item(SpeakerMixDialog &dialog, const QString &name) {
        auto *host = view(dialog);
        if (!host)
            return nullptr;
        if (auto *control = find(host->quickWindow()->contentItem(), name))
            return control;
        auto *window = prompt(dialog);
        return window && window->isVisible() ? find(window->contentItem(), name) : nullptr;
    }

    inline void click(SpeakerMixDialog &dialog, const QString &name) {
        QQuickItem *target = nullptr;
        QTRY_VERIFY((target = item(dialog, name)) && target->isVisible() && target->isEnabled());
        QPoint position;
        QTRY_VERIFY(([&] {
            position = target->mapToScene(target->boundingRect().center()).toPoint();
            return QRect(QPoint{}, target->window()->size()).contains(position);
        })());
        auto *host = view(dialog);
        if (target->window() == host->quickWindow())
            QTest::mouseClick(host, Qt::LeftButton, {}, position);
        else
            QTest::mouseClick(target->window(), Qt::LeftButton, {}, position);
    }
}
