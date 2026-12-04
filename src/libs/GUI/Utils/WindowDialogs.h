#ifndef LITE_GUI_WINDOWDIALOGS_H
#define LITE_GUI_WINDOWDIALOGS_H

#include "WindowOwner.h"
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <lite/Core/SingletonRegistry.h>

namespace WindowDialogs {
    // Keep the owning document busy for the lifetime of the modal interaction.
    class DialogExecution {
    public:
        explicit DialogExecution(const QWidget *dialog);
        ~DialogExecution();
        Q_DISABLE_COPY_MOVE(DialogExecution)
        static bool activeFor(const SingletonRegistry::Context &context);
    private:
        SingletonRegistry::Context m_context;
    };

    void setOwner(QDialog &dialog, Owner owner);
    QWindow *presentationWindow(const QWidget *widget);
    void centerOnOwner(QDialog &dialog);
    QWindow *blockingWindow(const QWidget *window);
    QWindow *blockingWindow(const QWindow &window);
    bool blocks(const QWidget *window);
    bool blocks(const QWindow &window);
    int exec(QDialog &dialog);
    QString getOpenFileName(QWidget *parent, const QString &caption, const QString &dir,
                            const QString &filter);
    QStringList getOpenFileNames(QWidget *parent, const QString &caption, const QString &dir,
                                 const QString &filter);
    QString getSaveFileName(QWidget *parent, const QString &caption, const QString &dir,
                            const QString &filter, QString *selectedFilter = nullptr,
                            Qt::WindowModality modality = Qt::WindowModal);
    QString getExistingDirectory(QWidget *parent, const QString &caption, const QString &dir = {});
    QString getText(QWidget *parent, const QString &title, const QString &label,
                    QLineEdit::EchoMode mode, const QString &text, bool *ok = nullptr);
    QMessageBox::StandardButton
        question(QWidget *parent, const QString &title, const QString &text,
                 QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
                 QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
    void warning(QWidget *parent, const QString &title, const QString &text);
    void critical(QWidget *parent, const QString &title, const QString &text);
    void information(QWidget *parent, const QString &title, const QString &text);
}

#endif
