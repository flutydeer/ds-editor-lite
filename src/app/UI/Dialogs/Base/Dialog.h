#ifndef DIALOG_H
#define DIALOG_H

#include <QDialog>
#include <QPointer>
#include <QDialogButtonBox>
#include <QVariantMap>
#include <lite/GUI/Utils/WindowOwner.h>
#include <memory>
#include <vector>

namespace QWK {
    class WidgetWindowAgent;
}

class QLabel;
class QObjectCleanupHandler;
class QVBoxLayout;
class QHBoxLayout;
class Button;
class DialogTitleBar;
class PlatformDialogButtonBox;
class QQuickItem;
class QQuickWidget;
class DialogFooterItem;

class DialogHeader;

class DialogButtonBar : public QWidget {
    Q_OBJECT

public:
    explicit DialogButtonBar(QWidget *parent = nullptr);
    ~DialogButtonBar() override;
    void addButton(Button *button, QDialogButtonBox::ButtonRole role);
    void reset();
    [[nodiscard]] QDialogButtonBox *buttonBox() const;
    [[nodiscard]] QQuickItem *contentItem() const;
    [[nodiscard]] QQuickItem *control(const Button &button) const;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QHBoxLayout *m_mainLayout;
    PlatformDialogButtonBox *m_buttonBox;
    QQuickWidget *m_surface;
    DialogFooterItem *m_footer;
};

class Dialog : public QDialog {
    Q_OBJECT
    Q_PROPERTY(QVariantMap dialogColors READ dialogColors NOTIFY dialogColorsChanged)

public:
    explicit Dialog(WindowDialogs::Owner parent = {}, Qt::WindowFlags f = Qt::WindowFlags());
    ~Dialog() override;
    int exec() override;

    void setTitle(const QString &title) const;
    void setMessage(const QString &msg) const;
    [[nodiscard]] QString message() const;
    void setPositiveButton(Button *button,
                           QDialogButtonBox::ButtonRole role = QDialogButtonBox::AcceptRole);
    void setNegativeButton(Button *button,
                           QDialogButtonBox::ButtonRole role = QDialogButtonBox::RejectRole);
    void setNeutralButton(Button *button,
                          QDialogButtonBox::ButtonRole role = QDialogButtonBox::ActionRole);

    QWidget *body() const;
    DialogButtonBar *buttonBar() const;
    [[nodiscard]] QVariantMap dialogColors() const;

    [[nodiscard]] QWK::WidgetWindowAgent *windowAgent() const;

    [[nodiscard]] static WindowDialogs::Owner globalParent();
    static void setGlobalContext(WindowDialogs::Owner parent);
    void setProjectModal(bool enabled = true);

signals:
    void dialogColorsChanged();

protected:
    QQuickWidget *createBodyView();
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    using QDialog::setLayout;

    static WindowDialogs::Owner m_globalParent;
    QPointer<QObjectCleanupHandler> m_documentDialogs;
    bool m_projectModal = false;
    class BlockedPeer;
    std::vector<std::unique_ptr<BlockedPeer>> m_blockedPeers;
    QWK::WidgetWindowAgent *m_agent = nullptr;
    DialogTitleBar *m_dialogTitleBar = nullptr;
    QVBoxLayout *m_mainLayout;
    DialogHeader *m_header = nullptr;
    QWidget *m_body = nullptr;
    DialogButtonBar *m_buttonBar = nullptr;
    Button *m_positiveButton = nullptr;
    Button *m_negativeButton = nullptr;
    Button *m_neutralButton = nullptr;
    QDialogButtonBox::ButtonRole m_positiveRole = QDialogButtonBox::AcceptRole;
    QDialogButtonBox::ButtonRole m_negativeRole = QDialogButtonBox::RejectRole;
    QDialogButtonBox::ButtonRole m_neutralRole = QDialogButtonBox::ActionRole;

    void createButtonBar();
    DialogHeader *header() const;
    void setButton();
};

#endif // DIALOG_H
