#ifndef PACKAGEMANAGERDIALOG_H
#define PACKAGEMANAGERDIALOG_H

#include "Model/AppStatus/AppStatus.h"
#include "UI/Dialogs/Base/Dialog.h"
#include <lite/PackageManager/Models/PackageInfo.h>

#include <QAbstractItemModel>

class QItemSelectionModel;
class QScrollArea;
class QStackedWidget;
class PackageDetailsContent;
class PackageFilterProxyModel;
class PackageListModel;
class PackageDetailsHeader;

class PackageManagerDialog : public Dialog {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *packages READ packages CONSTANT)
    Q_PROPERTY(int currentPackageRow READ currentPackageRow NOTIFY currentPackageChanged)
    Q_PROPERTY(QString packageCountText READ packageCountText NOTIFY packageCountChanged)
    Q_PROPERTY(bool installAvailable READ installAvailable NOTIFY installAvailabilityChanged)
    Q_PROPERTY(QVariantMap packageColors READ packageColors NOTIFY dialogColorsChanged)

public:
    explicit PackageManagerDialog(QWidget *parent = nullptr);
    ~PackageManagerDialog() override;

    QAbstractItemModel *packages() const;
    int currentPackageRow() const;
    QString packageCountText() const;
    bool installAvailable() const;
    QVariantMap packageColors() const;
    Q_INVOKABLE void filterPackages(const QString &pattern);
    Q_INVOKABLE void selectPackage(int row);

Q_SIGNALS:
    void currentPackageChanged();
    void packageCountChanged();
    void installAvailabilityChanged();

private slots:
    void onModuleStatusChanged(AppStatus::ModuleType module, AppStatus::ModuleStatus status);
    void onSelectionChanged(const QModelIndex &current);
    void onVerifyPackageRequested(const PackageInfo &package);

private:
    enum DetailsPanelState { PackageUnselected, PackageSelected };

    void initUi();
    void onInferenceModuleReady();
    void loadPackageList();
    QWidget *buildPackagePanel();
    QWidget *buildDetailsPanel();
    QWidget *buildDetailsPanelPlaceholder();

    QQuickWidget *listView = nullptr;
    QItemSelectionModel *selection = nullptr;

    QStackedWidget *detailsPanel = nullptr;
    QWidget *detailsPanelPlaceholder = nullptr;
    QScrollArea *detailsPanelContent = nullptr;

    PackageDetailsHeader *detailsHeader = nullptr;
    PackageDetailsContent *detailsContent = nullptr;
    PackageListModel *listModel = nullptr;
    PackageFilterProxyModel *proxyModel = nullptr;
    int packageCount = -1;
    bool canInstall = false;
};


#endif // PACKAGEMANAGERDIALOG_H
