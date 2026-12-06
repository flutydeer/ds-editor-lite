#ifndef PACKAGEMANAGERDIALOG_H
#define PACKAGEMANAGERDIALOG_H

#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <lite/PackageManager/Models/PackageInfo.h>

#include <QAbstractItemModel>

class QItemSelectionModel;
class PackageFilterProxyModel;
class PackageListModel;

class PackageManagerDialog : public QuickFormDialog {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *packages READ packages CONSTANT)
    Q_PROPERTY(int currentPackageRow READ currentPackageRow NOTIFY currentPackageChanged)
    Q_PROPERTY(QVariantMap packageDetails READ packageDetails NOTIFY packageDetailsChanged)
    Q_PROPERTY(QString packageCountText READ packageCountText NOTIFY packageCountChanged)
    Q_PROPERTY(bool installAvailable READ installAvailable NOTIFY installAvailabilityChanged)
    Q_PROPERTY(QVariantMap packageColors READ packageColors NOTIFY dialogColorsChanged)

public:
    explicit PackageManagerDialog(WindowDialogs::Owner parent = nullptr);
    ~PackageManagerDialog() override;

    QAbstractItemModel *packages() const;
    int currentPackageRow() const;
    QVariantMap packageDetails() const;
    QString packageCountText() const;
    bool installAvailable() const;
    QVariantMap packageColors() const;
    Q_INVOKABLE void filterPackages(const QString &pattern);
    Q_INVOKABLE void selectPackage(int row);
    Q_INVOKABLE void openPackageWebsite() const;
    Q_INVOKABLE void verifyPackage();

Q_SIGNALS:
    void currentPackageChanged();
    void packageDetailsChanged();
    void packageCountChanged();
    void installAvailabilityChanged();

protected:
    void placeInitialWindow() override;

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
    QVariantMap details;
    int packageCount = -1;
    bool canInstall = false;
};


#endif // PACKAGEMANAGERDIALOG_H
