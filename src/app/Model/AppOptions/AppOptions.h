#ifndef APPOPTIONS_H
#define APPOPTIONS_H

#define appOptions AppOptions::instance()

#include <lite/Core/Singleton.h>
#include "Options/AppearanceOption.h"
#include "Options/AutomationOption.h"
#include "Options/AudioOption.h"
#include "Options/DeveloperOption.h"
#include "Options/G2pLanguageOption.h"
#include "Options/FillLyricOption.h"
#include "Options/GeneralOption.h"
#include "Options/InferenceOption.h"
#include "Options/WindowOption.h"
#include "Global/AppOptionsGlobal.h"

#include <array>
#include <functional>
#include <optional>

class AppOptions : public QObject {
    Q_OBJECT

public:
    enum class LoadStatus { Missing, Loaded, Unreadable, Invalid, UnsupportedVersion };

    struct RuntimeSettings {
        QStringList packageSearchPaths;
        QString executionProvider;
        int selectedGpuIndex;
        QString selectedGpuId;
        bool runVocoderOnCpu;
    };

    explicit AppOptions(QObject *parent = nullptr);
    explicit AppOptions(QString configPath, QObject *parent = nullptr);
    ~AppOptions() override;

    LITE_SINGLETON_DECLARE_INSTANCE(AppOptions)
    Q_DISABLE_COPY_MOVE(AppOptions)

public:
    [[nodiscard]] QString configPath() const;
    [[nodiscard]] static AppOptionsGlobal::GraphicsBackend savedGraphicsBackend();
    [[nodiscard]] LoadStatus loadStatus() const;
    [[nodiscard]] bool isReadOnly() const;
    [[nodiscard]] bool canUpdateFile() const;

    // Capture restart-only values when the first process service starts.
    const RuntimeSettings &runtimeSettings();
    void useFallbackExecutionProvider(const QString &provider);

    bool saveAndNotify(AppOptionsGlobal::Option option,
                       const std::function<void()> &onCommitted = {});
    bool updateAndNotify(AppOptionsGlobal::Option option, const std::function<void()> &edit,
                         const std::function<void()> &onCommitted = {});
    void notifyOptionsChanged(AppOptionsGlobal::Option option);

    GeneralOption *general();
    AudioOption *audio();
    AppearanceOption *appearance();
    G2pLanguageOption *g2pLanguage();
    FillLyricOption *fillLyric();
    InferenceOption *inference();
    AutomationOption *automation();
    AppOptionsGlobal::DeveloperSettings *developer();
    WindowOption *window();

signals:
    void optionsChanged(AppOptionsGlobal::Option option);

private:
    struct Values {
        GeneralOption general;
        AudioOption audio;
        AppearanceOption appearance;
        G2pLanguageOption g2pLanguage;
        FillLyricOption fillLyric;
        InferenceOption inference;
        AutomationOption automation;
        DeveloperOption developer;
        WindowOption window;

        std::array<IOption *, 9> groups();
    };

    bool persist();
    bool commitFile(QJsonObject candidate);

    QString m_configPath;
    LoadStatus m_loadStatus;
    std::optional<QJsonObject> m_source;
    QJsonObject m_serialized;
    Values m_values;
    Values m_rollback = m_values;
    std::optional<RuntimeSettings> m_runtimeSettings;
};

#endif // APPOPTIONS_H
