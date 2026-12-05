#ifndef LITE_GUI_WINDOWDIALOGS_H
#define LITE_GUI_WINDOWDIALOGS_H

#include "WindowOwner.h"
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <lite/Core/SingletonRegistry.h>
#include <memory>
#include <vector>

namespace WindowDialogs {
    // Keep the owning document busy for the lifetime of the modal interaction.
    class DialogExecution {
    public:
        explicit DialogExecution(const QObject *requester);
        ~DialogExecution();
        Q_DISABLE_COPY_MOVE(DialogExecution)
        static bool activeFor(const SingletonRegistry::Context &context);
    private:
        SingletonRegistry::Context m_context;
    };

    class ProjectModalScope {
    public:
        ProjectModalScope(QWindow &dialog, const QObject *requester);

    private:
        DialogExecution m_execution;
        std::vector<std::unique_ptr<QObject>> m_blockedPeers;
    };

    void setOwner(QDialog &dialog, Owner owner);
    QWindow *presentationWindow(const QWidget *widget);
    void centerOnOwner(QDialog &dialog);
    void centerOnOwner(QWindow &dialog);
    QWindow *blockingWindow(const QWidget *window);
    QWindow *blockingWindow(const QWindow &window);
    bool blocks(const QWidget *window);
    bool blocks(const QWindow &window);
    int exec(QDialog &dialog);
    QString getOpenFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter);
    QStringList getOpenFileNames(Owner parent, const QString &caption, const QString &dir,
                                 const QString &filter);
    QString getSaveFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter, QString *selectedFilter = nullptr,
                            Qt::WindowModality modality = Qt::WindowModal);
    QString getExistingDirectory(Owner parent, const QString &caption, const QString &dir = {});
    QString getText(Owner parent, const QString &title, const QString &label,
                    QLineEdit::EchoMode mode, const QString &text, bool *ok = nullptr);
    QMessageBox::StandardButton
        question(Owner parent, const QString &title, const QString &text,
                 QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
                 QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
    void warning(Owner parent, const QString &title, const QString &text);
    void critical(Owner parent, const QString &title, const QString &text);
    void information(Owner parent, const QString &title, const QString &text);
}

#endif
