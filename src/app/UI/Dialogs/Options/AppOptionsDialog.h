#ifndef APPOPTIONSDIALOG_H
#define APPOPTIONSDIALOG_H

#include "Global/AppOptionsGlobal.h"
#include <lite/GUI/Utils/WindowOwner.h>
#include <QQuickWidget>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class OptionPageModel;
class GpuInfo;

// Settings panel shared by standalone and embedded hosts.
class AppOptionsDialog : public QQuickWidget {
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(QVariantList nativePages READ nativePages NOTIFY currentPageChanged)
    Q_PROPERTY(QStringList pageNames READ pageNames NOTIFY pageNamesChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(qreal animationScale READ animationScale NOTIFY animationScaleChanged)
    Q_PROPERTY(QFont controlFont READ font NOTIFY appearanceChanged)
public:
    explicit AppOptionsDialog(QWidget *parent = nullptr,
                              std::function<QList<GpuInfo>(const QString &)> gpuDetector = {});
    ~AppOptionsDialog() override;
    void selectOption(AppOptionsGlobal::Option option);
    void setAutomationCustomPermissionOperationIds(QStringList operationIds);
    static void showStandaloneDialog(AppOptionsGlobal::Option option, WindowDialogs::Owner parent = {});

    int currentPage() const {
        return m_currentPage;
    }

    void setCurrentPage(int page);
    bool finish();
    QVariantList nativePages() const;
    Q_INVOKABLE void focusChoice(QQuickItem *choice);
    Q_INVOKABLE void choiceClosed(QQuickItem *content);
    QStringList pageNames() const;
    QVariantMap colors() const;
    qreal animationScale() const;

signals:
    void currentPageChanged();
    void pageNamesChanged();
    void appearanceChanged();
    void animationScaleChanged();

protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    OptionPageModel *ensurePage(int index);
    bool moveFormFocus(bool forward);
    std::function<QList<GpuInfo>(const QString &)> m_gpuDetector;
    int m_currentPage = -1;
    QList<OptionPageModel *> m_pages;
    QStringList m_automationCustomPermissionOperationIds;
};

#endif // APPOPTIONSDIALOG_H
