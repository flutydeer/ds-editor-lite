#ifndef LITE_GUI_WINDOWDIALOGS_H
#define LITE_GUI_WINDOWDIALOGS_H

#include "WindowOwner.h"
#include <QDialog>
#include <lite/Core/SingletonRegistry.h>
#include <functional>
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
                            const QString &filter, QString *selectedFilter = nullptr);
    QStringList getOpenFileNames(Owner parent, const QString &caption, const QString &dir,
                                 const QString &filter);
    QString getSaveFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter, QString *selectedFilter = nullptr,
                            Qt::WindowModality modality = Qt::WindowModal);
    // Delivers the selected directory after the modal picker closes.
    void chooseDirectory(Owner parent, const QString &caption, const QString &dir,
                         std::function<void(const QString &)> selected);
}

#endif
