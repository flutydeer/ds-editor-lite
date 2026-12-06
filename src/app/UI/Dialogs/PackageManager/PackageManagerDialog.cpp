#include "PackageManagerDialog.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"

#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/PackageManager/PackageFilterProxyModel.h"
#include "UI/Dialogs/PackageManager/PackageListModel.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/Support/ObjectContext.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QScreen>
#include <QTextDocument>
#include <QTextStream>

namespace {
    PackageInfo fromAutomationDto(const Automation::PackageDto &package) {
        QList<SingerInfo> singers;
        for (const auto &singer : package.singers) {
            singers.append(singer.info);
        }
        PackageInfo result(package.id, package.version, package.vendor, package.description,
                           package.license, package.readme, package.url, package.path, singers);
        result.setLocalizedVendor(package.localizedVendor);
        result.setLocalizedDescription(package.localizedDescription);
        result.setLocalizedLicense(package.localizedLicense);
        return result;
    }

    QString packageReadme(const PackageInfo &package) {
        if (package.readme().isEmpty())
            return QCoreApplication::translate("ReadMeCard", "No readme file.");

        QFile file(QFileInfo(package.path(), package.readme()).absoluteFilePath());
        if (file.size() > 64 * 1024)
            return QCoreApplication::translate("ReadMeCard", "File is too large to read.");
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return QCoreApplication::translate("ReadMeCard", "Failed to open file.");

        QTextStream contents(&file);
        return contents.readAll();
    }
}

PackageManagerDialog::PackageManagerDialog(WindowDialogs::Owner parent) : QuickFormDialog(parent) {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    setModality(Qt::ApplicationModal);
    initUi();
}

PackageManagerDialog::~PackageManagerDialog() {
    setFormSource({});
}

void PackageManagerDialog::placeInitialWindow() {
    if (const auto *display = screen()) {
        const auto available = display->availableGeometry().marginsRemoved(frameMargins()).size();
        if (!available.isEmpty()) {
            setMinimumWidth(qMin(minimumWidth(), available.width()));
            resize(size().boundedTo(available));
        }
    }
    QuickFormDialog::placeInitialWindow();
}

QAbstractItemModel *PackageManagerDialog::packages() const {
    return proxyModel;
}

int PackageManagerDialog::currentPackageRow() const {
    return selection->currentIndex().row();
}

QVariantMap PackageManagerDialog::packageDetails() const {
    return details;
}

QString PackageManagerDialog::packageCountText() const {
    return packageCount < 0 ? QString{} : tr("Installed (%L1)").arg(packageCount);
}

bool PackageManagerDialog::installAvailable() const {
    return canInstall;
}

QVariantMap PackageManagerDialog::packageColors() const {
    auto colors = dialogColors();
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"accent.subtle", "border.subtle", "selection.fill",
                           "scrollbar.handlePressed", "text.emphasis"}) {
        const auto token = QString::fromLatin1(key);
        colors.insert(token, theme->semanticColor(token));
    }
    return colors;
}

void PackageManagerDialog::filterPackages(const QString &pattern) {
    proxyModel->setFilterString(pattern);
}

void PackageManagerDialog::selectPackage(int row) {
    const auto index = proxyModel->index(row, 0);
    if (index.isValid())
        selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
}

void PackageManagerDialog::onModuleStatusChanged(AppStatus::ModuleType module,
                                                 AppStatus::ModuleStatus status) {
    if (module != AppStatus::ModuleType::Inference)
        return;
    if (status == AppStatus::ModuleStatus::Ready)
        onInferenceModuleReady();
}

const PackageInfo *PackageManagerDialog::selectedPackage() const {
    const auto source = proxyModel->mapToSource(selection->currentIndex());
    return source.isValid() ? &listModel->getPackage(source) : nullptr;
}

void PackageManagerDialog::onSelectionChanged() {
    details.clear();
    if (const auto *package = selectedPackage()) {
        const auto selected = selection->currentIndex();
        auto description = package->displayDescription(UiLanguageManager::currentBcp47Candidates());
        if (description.isEmpty())
            description = QCoreApplication::translate("DescriptionCard", "No description.");
        const auto readme = packageReadme(*package);
        details = {{QStringLiteral("id"), selected.data(PackageListModel::IdRole)},
                   {QStringLiteral("vendor"), selected.data(PackageListModel::VendorRole)},
                   {QStringLiteral("version"), selected.data(PackageListModel::VersionRole)},
                   {QStringLiteral("websiteAvailable"), !package->url().isEmpty()},
                   {QStringLiteral("description"), description},
                   {QStringLiteral("descriptionRich"), Qt::mightBeRichText(description)},
                   {QStringLiteral("readme"), readme},
                   {QStringLiteral("readmeRich"), Qt::mightBeRichText(readme)}};
    }
    emit currentPackageChanged();
    emit packageDetailsChanged();
}

void PackageManagerDialog::openPackageWebsite() const {
    if (const auto *package = selectedPackage(); package && !package->url().isEmpty())
        QDesktopServices::openUrl(package->url());
}

void PackageManagerDialog::verifyPackage() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    const auto *package = selectedPackage();
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!package || package->isEmpty() || !runtime)
        return;
    const auto path = package->path();
    const auto validation = runtime->packages().validatePackage(path);
    auto *dialog = new MessageDialog(tr("Verify Package"), {}, this);
    dialog->setProjectModal();
    dialog->addButton(tr("OK"), QDialogButtonBox::Ok, QDialogButtonBox::AcceptRole);
    if (!validation) {
        dialog->setStatusIcon(MessageDialog::StatusIcon::Critical);
        dialog->setMessage(validation.getError().message);
    } else if (const auto &report = validation.get(); report.items.isEmpty()) {
        dialog->setStatusIcon(MessageDialog::StatusIcon::Information);
        dialog->setMessage(tr("No issues found in package:\n%1").arg(path));
    } else {
        dialog->setStatusIcon(report.hasErrors ? MessageDialog::StatusIcon::Critical
                                               : MessageDialog::StatusIcon::Warning);
        dialog->setMessage(report.hasErrors ? tr("Package verification failed.")
                                            : tr("Package verification completed with warnings."));
        QStringList lines;
        for (const auto &item : report.items) {
            QString severity;
            switch (item.severity) {
                case Automation::PackageValidationSeverity::Error:
                    severity = tr("Error");
                    break;
                case Automation::PackageValidationSeverity::Warning:
                    severity = tr("Warning");
                    break;
                case Automation::PackageValidationSeverity::Info:
                default:
                    severity = tr("Info");
                    break;
            }
            QString line = QStringLiteral("[%1] ").arg(severity);
            if (!item.path.isEmpty())
                line += item.path + QStringLiteral(": ");
            line += item.message;
            if (!item.actualValue.isEmpty())
                line += tr("\n  Actual: %1").arg(item.actualValue);
            if (!item.recommendation.isEmpty())
                line += tr("\n  Recommendation: %1").arg(item.recommendation);
            lines.append(line);
        }
        dialog->setDetailedText(lines.join(QStringLiteral("\n\n")));
    }
    connect(this, &QWindow::visibleChanged, dialog, [dialog](bool visible) {
        if (!visible)
            dialog->reject();
    });
    connect(dialog, &QuickDialogWindow::closed, dialog, &QObject::deleteLater);
    dialog->show();
}

void PackageManagerDialog::initUi() {
    listModel = new PackageListModel(this);
    proxyModel = new PackageFilterProxyModel(this);
    proxyModel->setSourceModel(listModel);
    selection = new QItemSelectionModel(proxyModel, this);

    setFormMargins({});
    setFormSource(QUrl(QStringLiteral("qrc:/ui/packages/PackageManagerForm.qml")),
                  {{"controller", QVariant::fromValue(this)},
                   {"controlFont", QGuiApplication::font()}});

    connect(selection, &QItemSelectionModel::currentChanged, this,
            &PackageManagerDialog::onSelectionChanged);
    connect(proxyModel, &QAbstractItemModel::rowsInserted, this,
            &PackageManagerDialog::currentPackageChanged);
    connect(proxyModel, &QAbstractItemModel::rowsRemoved, this,
            &PackageManagerDialog::currentPackageChanged);
    connect(proxyModel, &QAbstractItemModel::layoutChanged, this,
            &PackageManagerDialog::currentPackageChanged);
    connect(proxyModel, &QAbstractItemModel::modelReset, this,
            &PackageManagerDialog::onSelectionChanged);

    if (appStatus->inferEngineEnvStatus != AppStatus::ModuleStatus::Ready) {
        connect(appStatus, &AppStatus::moduleStatusChanged, this,
                &PackageManagerDialog::onModuleStatusChanged);
    } else
        onInferenceModuleReady();

    resize(1280, 768);
    setMinimumWidth(960);
    setTitle(tr("Package Manager"));
}

void PackageManagerDialog::onInferenceModuleReady() {
    canInstall = true;
    emit installAvailabilityChanged();
    loadPackageList();
}

void PackageManagerDialog::loadPackageList() {
    const SingletonRegistry::Scope scope(ObjectContext::of(this));
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!runtime)
        return;
    const auto packageResult = runtime->packages().getInstalledPackages();
    if (!packageResult)
        return;
    QList<PackageInfo> packages;
    for (const auto &package : packageResult.get())
        packages.append(fromAutomationDto(package));
    packageCount = static_cast<int>(packages.size());
    listModel->setPackages(std::move(packages));
    emit packageCountChanged();
}
