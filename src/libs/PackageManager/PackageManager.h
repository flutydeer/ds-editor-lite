#ifndef PACKAGEMANAGER_H
#define PACKAGEMANAGER_H

#define packageManager PackageManager::instance()

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <lite/PackageManager/Models/GetInstalledPackagesResult.h>
#include <lite/ADT/Expected.h>
#include <lite/Core/Singleton.h>

#include <QObject>
#include <QStringList>

namespace srt::core {
    class Error;
}

class PackageManager final : public QObject {
    Q_OBJECT

private:
    explicit PackageManager(QObject *parent = nullptr, std::function<bool()> waitForSession = {});
    ~PackageManager() override;

public:
    LITE_SINGLETON_DECLARE_INSTANCE(PackageManager)
    Q_DISABLE_COPY_MOVE(PackageManager)

public:
    enum class ModuleStatus { Loading, Ready, Error };
    using RefreshCommitGate = std::function<bool()>;

    // searchPaths: directories to scan for packages. Supplied by the app (from
    // its settings) so the library does not depend on AppOptions.
    void initialize(const QStringList &searchPaths);

    [[nodiscard]]
    Expected<GetInstalledPackagesResult, GetInstalledPackagesError>
        refreshInstalledPackages(const QStringList &searchPaths, RefreshCommitGate commitGate = {});

    GetInstalledPackagesResult installedPackages() const;
    PackageInfo findPackageByIdentifier(const SingerIdentifier &identifier) const;
    SingerInfo findSingerByIdentifier(const SingerIdentifier &identifier) const;

Q_SIGNALS:
    void packagesRefreshed(QList<PackageInfo> packages);
    // Package-scan lifecycle. The app maps this to AppStatus::packageModuleStatus
    // so the library stays free of AppStatus.
    void moduleStatusChanged(PackageManager::ModuleStatus status);

private:
    static QString srtErrorToString(const srt::core::Error &error);

    struct RefreshRequest;
    void publishStatus(ModuleStatus status);

    const std::function<bool()> m_waitForSession;
    mutable std::mutex m_refreshMutex;
    std::condition_variable m_refreshCompleted;
    std::shared_ptr<RefreshRequest> m_refresh;
    bool m_initializing = false;
    std::optional<ModuleStatus> m_status;
    GetInstalledPackagesResult m_result;
    uint64_t m_catalogGeneration = 0;
    QHash<SingerIdentifier, PackageInfo> m_packageLocator;
    QHash<SingerIdentifier, SingerInfo> m_singerLocator;
};

#endif // PACKAGEMANAGER_H
