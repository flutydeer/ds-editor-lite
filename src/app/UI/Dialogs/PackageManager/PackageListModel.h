#ifndef PACKAGELISTMODEL_H
#define PACKAGELISTMODEL_H

#include <QAbstractListModel>

#include <lite/PackageManager/Models/PackageInfo.h>

class PackageListModel : public QAbstractListModel {
public:
    enum Role { PackageRole = Qt::UserRole, IdRole, VendorRole, VersionRole };

    explicit PackageListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {
    }

    [[nodiscard]] const PackageInfo &getPackage(const QModelIndex &index) const;
    void setPackages(QList<PackageInfo> packages);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

private:
    QList<PackageInfo> m_packages;
};
#endif // PACKAGELISTMODEL_H
