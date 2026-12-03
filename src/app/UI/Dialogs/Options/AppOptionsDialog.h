#ifndef APPOPTIONSDIALOG_H
#define APPOPTIONSDIALOG_H

#include "Global/AppOptionsGlobal.h"
#include <QQuickWidget>
#include <QStringList>
#include <QVariantMap>

class IOptionPage;
class AppearancePage;
class QStackedWidget;

// Settings panel shared by standalone and embedded hosts.
class AppOptionsDialog : public QQuickWidget {
    Q_OBJECT
    Q_PROPERTY(int currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)
    Q_PROPERTY(QObject *appearancePage READ appearancePage NOTIFY currentPageChanged)
    Q_PROPERTY(QStringList pageNames READ pageNames NOTIFY pageNamesChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY appearanceChanged)
    Q_PROPERTY(QFont controlFont READ font NOTIFY appearanceChanged)
public:
    explicit AppOptionsDialog(QWidget *parent = nullptr);
    ~AppOptionsDialog() override;
    void selectOption(AppOptionsGlobal::Option option);
    void setAutomationCustomPermissionOperationIds(QStringList operationIds);
    static void showStandaloneDialog(AppOptionsGlobal::Option option, QWidget *parent = nullptr);

    int currentPage() const {
        return m_currentPage;
    }

    void setCurrentPage(int page);
    QObject *appearancePage() const;
    Q_INVOKABLE void focusChoice(QQuickItem *choice);
    Q_INVOKABLE void choiceClosed(QQuickItem *content);
    QStringList pageNames() const;
    QVariantMap colors() const;

signals:
    void currentPageChanged();
    void pageNamesChanged();
    void appearanceChanged();

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    IOptionPage *ensurePage(int index);
    int m_currentPage = -1;
    AppearancePage *m_appearance = nullptr;
    QStackedWidget *m_pageContent;
    QList<IOptionPage *> m_pages;
    QStringList m_automationCustomPermissionOperationIds;
};

#endif // APPOPTIONSDIALOG_H
