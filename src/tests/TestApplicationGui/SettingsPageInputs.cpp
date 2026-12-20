#include "SettingsPageInputs.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/WindowDialogs.h"

#include "Model/AppOptions/AppOptions.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/Base/RestartDialog.h"

#include <QGuiApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJSValue>
#include <QJsonObject>
#include <QPointer>
#include <QScopeGuard>
#include <QtTest/QTest>

namespace TestSupport {
    RestartDialog *restartPrompt(const AppOptionsDialog &page) {
        auto *prompt = qobject_cast<RestartDialog *>(QGuiApplication::modalWindow());
        return prompt && prompt->transientParent() == &page ? prompt : nullptr;
    }

    void deferRestart(AppOptionsDialog &page) {
        QPointer<RestartDialog> prompt;
        QTRY_VERIFY((prompt = restartPrompt(page)));
        const auto closePrompt = qScopeGuard([&] {
            if (prompt)
                prompt->reject();
        });
        QVERIFY(TestSupport::clickDialogButton(*prompt, RestartDialog::tr("Restart Later")));
        QVERIFY(!prompt || !prompt->isVisible());
    }

    QStringList optionPaths(QQuickItem *control) {
        const auto paths = control->property("paths");
        return paths.metaType() == QMetaType::fromType<QJSValue>()
                   ? paths.value<QJSValue>().toVariant().toStringList()
                   : paths.toStringList();
    }

    void readSavedOptions(QJsonObject &options) {
        QFile config(appOptions->configPath());
        QVERIFY(config.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const auto saved = QJsonDocument::fromJson(config.readAll(), &error);
        QCOMPARE(error.error, QJsonParseError::NoError);
        QVERIFY(saved.isObject());
        options = saved.object();
    }
}
