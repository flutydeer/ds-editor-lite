#include "PackageListModel.h"
#include "Utils/UiLanguageManager.h"

const PackageInfo &PackageListModel::getPackage(const QModelIndex &index) const {
    return m_packages.at(index.row());
}

void PackageListModel::setPackages(QList<PackageInfo> packages) {
    beginResetModel();
    m_packages = std::move(packages);
    endResetModel();
}

int PackageListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_packages.size();
}

QVariant PackageListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_packages.size())
        return {};

    const auto &package = m_packages.at(index.row());
    switch (role) {
        case PackageRole:
            return QVariant::fromValue(package);
        case IdRole:
            return package.id();
        case VendorRole:
            return package.displayVendor(UiLanguageManager::currentBcp47Candidates());
        case VersionRole:
            return QLatin1Char('v') + package.version().toString();
        default:
            return {};
    }
}

QHash<int, QByteArray> PackageListModel::roleNames() const {
    return {{IdRole, "packageId"}, {VendorRole, "packageVendor"}, {VersionRole, "packageVersion"}};
}
