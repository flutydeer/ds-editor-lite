#include "PackageManagerDialog.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppStatus/AppStatus.h"

#include "UI/Dialogs/PackageManager/PackageFilterProxyModel.h"
#include "UI/Dialogs/PackageManager/PackageListModel.h"
#include "UI/Utils/QuickIconProvider.h"
#include "UI/Utils/QuickWidgetDirectTouch.h"
#include "UI/Utils/QuickWidgetOrigin.h"
#include "Utils/UiLanguageManager.h"
#include <lite/GUI/Theme/ThemeManager.h>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QMessageBox>
#include <QQuickItem>
#include <QQuickWidget>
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

PackageManagerDialog::PackageManagerDialog(WindowDialogs::Owner parent) : Dialog(parent) {
    setWindowModality(Qt::ApplicationModal);
    initUi();
}

PackageManagerDialog::~PackageManagerDialog() {
    if (view)
        view->setSource({});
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
    const auto *package = selectedPackage();
    auto *runtime = AppContext::instance<Automation::CoreRuntime>();
    if (!package || package->isEmpty() || !runtime)
        return;
    const auto path = package->path();
    const auto validation = runtime->packages().validatePackage(path);
    if (!validation) {
        WindowDialogs::critical(this, tr("Verify Package"), validation.getError().message);
        return;
    }
    const auto &report = validation.get();

    if (report.items.isEmpty()) {
        WindowDialogs::information(this, tr("Verify Package"),
                                   tr("No issues found in package:\n%1").arg(path));
        return;
    }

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
        if (!item.path.isEmpty()) {
            line += item.path + QStringLiteral(": ");
        }
        line += item.message;
        if (!item.actualValue.isEmpty()) {
            line += tr("\n  Actual: %1").arg(item.actualValue);
        }
        if (!item.recommendation.isEmpty()) {
            line += tr("\n  Recommendation: %1").arg(item.recommendation);
        }
        lines.append(line);
    }

    QMessageBox messageBox(report.hasErrors ? QMessageBox::Critical : QMessageBox::Warning,
                           tr("Verify Package"),
                           report.hasErrors ? tr("Package verification failed.")
                                            : tr("Package verification completed with warnings."),
                           QMessageBox::Ok, this);
    messageBox.setDetailedText(lines.join(QStringLiteral("\n\n")));
    messageBox.setWindowModality(Qt::WindowModal);
    WindowDialogs::exec(messageBox);
}

void PackageManagerDialog::initUi() {
    listModel = new PackageListModel(this);
    proxyModel = new PackageFilterProxyModel(this);
    proxyModel->setSourceModel(listModel);
    selection = new QItemSelectionModel(proxyModel, this);

    view = createBodyView();
    view->setObjectName(QStringLiteral("packageManagerView"));
    enableQuickWidgetDirectTouch(*view);
    installEditorQuickIcons(*view->engine());
    view->setInitialProperties({{"controller", QVariant::fromValue(this)},
                                {"controlFont", font()}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/packages/PackageManagerForm.qml")));
    if (auto *root = view->rootObject()) {
        observeQuickWidgetOrigin(
            *view, *root, [root](QPointF origin) { root->setProperty("rootOrigin", origin); });
    }

    auto mainLayout = new QHBoxLayout;
    mainLayout->addWidget(view);
    mainLayout->setContentsMargins({});
    mainLayout->setSpacing(0);
    body()->setContentsMargins({});
    body()->setLayout(mainLayout);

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
    setWindowTitle(tr("Package Manager"));
}

void PackageManagerDialog::onInferenceModuleReady() {
    canInstall = true;
    emit installAvailabilityChanged();
    loadPackageList();
}

void PackageManagerDialog::loadPackageList() {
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
