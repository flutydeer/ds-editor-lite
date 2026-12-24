#include "OptionPageModel.h"
#include "SettingsPathEditor.h"

#include "AppOptionsDialog.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Utils/Decibellinearizer.h"
#include "UI/Utils/NumericExpression.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QLocale>
#include <QPointer>
#include <qqml.h>
#include <algorithm>

static void registerSettingsKeys() {
    qmlRegisterType<SettingsPathEditor>("DsEditor.Options", 1, 0, "SettingsPathEditor");
    qmlRegisterUncreatableMetaObject(Setting::staticMetaObject, "DsEditor.Options", 1, 0,
                                     "Setting", "Settings page identifiers");
}
Q_COREAPP_STARTUP_FUNCTION(registerSettingsKeys)

OptionPageModel::OptionPageModel(AppOptionsDialog *host, AppOptionsGlobal::Option option)
    : OptionPageModel(host, {option}) {
}

OptionPageModel::OptionPageModel(AppOptionsDialog *host,
                                 std::initializer_list<AppOptionsGlobal::Option> options)
    : QObject(host), m_host(host), m_options(options) {
    connect(appOptions, &AppOptions::optionsChanged, this,
            [this](AppOptionsGlobal::Option changed) {
                if (changed == AppOptionsGlobal::All || m_options.contains(changed))
                    emit valuesChanged();
            });
}

int OptionPageModel::choiceWidth(Setting::Key key, const OptionChoiceList &entries,
                                 const QFont &font) const {
    constexpr int emptyChoiceCharacters = 7;
    const QFontMetrics metrics(font);
    const bool language = key == Key::SingingLanguage;
    int widest = 0;
    for (const auto &entry : entries) {
        const int width = language ? metrics.horizontalAdvance(entry.text)
                                   : metrics.boundingRect(entry.text).width();
        widest = std::max(widest, width);
    }
    if (entries.isEmpty() && !language)
        widest = emptyChoiceCharacters * metrics.horizontalAdvance(u'x');
    return widest + (language ? 52 : 48);
}

double OptionPageModel::decibelsToSlider(double value) const {
    return DecibelLinearizer::decibelToLinearValue(value);
}

double OptionPageModel::sliderToDecibels(double value) const {
    return DecibelLinearizer::linearValueToDecibel(value);
}

double OptionPageModel::evaluateExpression(QString text) const {
    return NumericExpression::evaluate(std::move(text));
}

void OptionPageModel::browse(Setting::Key key) {
    WindowDialogs::chooseDirectory(
        m_host, QCoreApplication::translate("SettingsPathList", "Browse directory"), {},
        [page = QPointer(this), key](const QString &path) {
            if (!page)
                return;
            auto paths = page->values().get(key).toStringList();
            paths.append(QDir::toNativeSeparators(path));
            page->commit(key, paths);
        });
}

QStringList OptionPageModel::droppedPaths(Setting::Key, const QList<QUrl> &urls) const {
    QStringList entries;
    for (const auto &url : urls) {
        if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isDir())
            entries.append(QDir::toNativeSeparators(url.toLocalFile()));
    }
    return entries;
}

Automation::SettingsAutomationFacade *OptionPageModel::settingsFacade() {
    if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
        return &runtime->settings();
    fail(AppOptionsDialog::tr("Settings are unavailable."));
    return nullptr;
}

std::optional<OptionPageModel::SettingsEdit> OptionPageModel::readSettings() {
    auto *facade = settingsFacade();
    if (!facade)
        return std::nullopt;
    auto snapshot = facade->getSettings();
    if (!snapshot) {
        fail(snapshot.getError().message);
        return std::nullopt;
    }
    return SettingsEdit{*facade, std::move(snapshot.get())};
}

bool OptionPageModel::fail(const QString &message, const QString &modalTitle) {
    emit valuesChanged();
    const auto title = modalTitle.isEmpty() ? AppOptionsDialog::tr("Options") : modalTitle;
    emit writeFailed(title, message, !modalTitle.isEmpty());
    return false;
}
