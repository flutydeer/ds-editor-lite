#ifndef APPOPTIONSDIALOG_H
#define APPOPTIONSDIALOG_H

#include "Bootstrap/AppEnvironment.h"
#include "Global/AppOptionsGlobal.h"
#include "UI/Dialogs/Base/QuickDialogWindow.h"
#include <QFont>
#include <QStringList>
#include <QUrl>
#include <functional>

class OptionPageModel;
class GpuInfo;

struct OptionPageInputs {
    std::function<QList<GpuInfo>(const QString &)> gpuDetector;
    AppEnvironment::GraphicsBackendOverrides graphics =
        AppEnvironment::GraphicsBackendOverrides::current();
};

class AppOptionsDialog final : public QuickDialogWindow {
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(QList<QObject *> nativePages READ nativePages NOTIFY currentPageChanged)
    Q_PROPERTY(QStringList pageNames READ pageNames NOTIFY pageNamesChanged)
    Q_PROPERTY(qreal animationScale READ animationScale NOTIFY animationScaleChanged)
    Q_PROPERTY(QFont controlFont READ controlFont NOTIFY appearanceChanged)
    Q_PROPERTY(QString automationError READ automationError NOTIFY automationErrorChanged)
    Q_PROPERTY(QString settingsWarning READ settingsWarning NOTIFY pageNamesChanged)
    Q_PROPERTY(bool gpuRowVisible READ gpuRowVisible NOTIFY gpuRowVisibleChanged)
public:
    explicit AppOptionsDialog(WindowDialogs::Owner owner = {}, OptionPageInputs inputs = {});
    ~AppOptionsDialog() override;
    static int pageIndex(AppOptionsGlobal::Option option);
    AppOptionsGlobal::Option currentOption() const;
    void selectOption(AppOptionsGlobal::Option option);
    void setAutomationCustomPermissionOperationIds(QStringList operationIds);
    static void showStandaloneDialog(AppOptionsGlobal::Option option, WindowDialogs::Owner parent = {});

    int currentPage() const {
        return m_currentPage;
    }

    void setCurrentPage(int page);
    QList<QObject *> nativePages() const;
    QStringList pageNames() const;
    Q_INVOKABLE QString pageIcon(int index) const;
    Q_INVOKABLE QUrl pageSource(int index) const;
    QFont controlFont() const;
    qreal animationScale() const;
    QString automationError() const;
    QString settingsWarning() const;
    Q_INVOKABLE void revealSettingsFile() const;
    bool gpuRowVisible() const;

signals:
    void searchRequested();
    void cancelRequested();
    void currentPageChanged();
    void pageNamesChanged();
    void appearanceChanged();
    void animationScaleChanged();
    void automationErrorChanged();
    void gpuRowVisibleChanged();

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    bool finish();
    OptionPageModel *ensurePage(int index);
    bool moveFormFocus(bool forward);
    OptionPageInputs m_inputs;
    int m_currentPage = -1;
    QList<OptionPageModel *> m_pages;
    QStringList m_automationCustomPermissionOperationIds;
};

#endif // APPOPTIONSDIALOG_H
