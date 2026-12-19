#ifndef PACKAGEMANAGERDIALOG_H
#define PACKAGEMANAGERDIALOG_H

#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <lite/PackageManager/Models/PackageInfo.h>

#include <QAbstractItemModel>

class QItemSelectionModel;
class PackageFilterProxyModel;
class PackageListModel;

struct PackageDetails {
    Q_GADGET
    Q_PROPERTY(QString id MEMBER id)
    Q_PROPERTY(QString vendor MEMBER vendor)
    Q_PROPERTY(QString version MEMBER version)
    Q_PROPERTY(bool websiteAvailable MEMBER websiteAvailable)
    Q_PROPERTY(QString description MEMBER description)
    Q_PROPERTY(bool descriptionRich MEMBER descriptionRich)
    Q_PROPERTY(QString readme MEMBER readme)
    Q_PROPERTY(bool readmeRich MEMBER readmeRich)
public:
    QString id;
    QString vendor;
    QString version;
    bool websiteAvailable = false;
    QString description;
    bool descriptionRich = false;
    QString readme;
    bool readmeRich = false;

    bool operator==(const PackageDetails &) const = default;
};

class PackageManagerDialog : public QuickFormDialog {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *packages READ packages CONSTANT)
    Q_PROPERTY(int currentPackageRow READ currentPackageRow NOTIFY currentPackageChanged)
    Q_PROPERTY(PackageDetails packageDetails MEMBER details NOTIFY packageDetailsChanged)
    Q_PROPERTY(QString packageCountText READ packageCountText NOTIFY packageCountChanged)
    Q_PROPERTY(bool installAvailable READ installAvailable NOTIFY installAvailabilityChanged)

public:
    explicit PackageManagerDialog(WindowDialogs::Owner parent = nullptr);
    ~PackageManagerDialog() override;

    QAbstractItemModel *packages() const;
    int currentPackageRow() const;
    QString packageCountText() const;
    bool installAvailable() const;
    Q_INVOKABLE void filterPackages(const QString &pattern);
    Q_INVOKABLE void selectPackage(int row);
    Q_INVOKABLE void openPackageWebsite() const;
    Q_INVOKABLE void verifyPackage();

Q_SIGNALS:
    void currentPackageChanged();
    void packageDetailsChanged();
    void packageCountChanged();
    void installAvailabilityChanged();

private slots:
    void onModuleStatusChanged(AppStatus::ModuleType module, AppStatus::ModuleStatus status);
    void onSelectionChanged();

private:
    void initUi();
    void onInferenceModuleReady();
    void loadPackageList();
    const PackageInfo *selectedPackage() const;

    QItemSelectionModel *selection = nullptr;
    PackageListModel *listModel = nullptr;
    PackageFilterProxyModel *proxyModel = nullptr;
    PackageDetails details;
    int packageCount = -1;
    bool canInstall = false;
};


#endif // PACKAGEMANAGERDIALOG_H
