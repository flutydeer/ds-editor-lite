#ifndef LITE_GUI_WINDOWDIALOGS_H
#define LITE_GUI_WINDOWDIALOGS_H

#include "WindowOwner.h"
#include <lite/Core/SingletonRegistry.h>
#include <QObject>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace WindowDialogs {
    class DialogActivity final : public QObject {
        Q_OBJECT
    public:
        static DialogActivity &instance();
        static qsizetype depthFor(const SingletonRegistry::Context &context);

    signals:
        void depthChanged(const SingletonRegistry::Context &context, qsizetype depth);
    };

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
        // A null document owner blocks input without delaying pending model results.
        ProjectModalScope(QWindow &dialog, const QObject *documentOwner);

    private:
        std::optional<DialogExecution> m_execution;
        std::vector<std::unique_ptr<QObject>> m_blockedPeers;
    };

    // The main and detached editing surfaces share a modal owner for each project.
    void associateProjectWindow(QWindow &window, QWindow &mainWindow);
    void centerOnOwner(QWindow &dialog);
    QWindow *blockingWindow(const QWindow &window);
    bool blocks(const QWindow &window);
    enum class FileMode { OpenFile, OpenFiles, SaveFile };
    struct FileSelection {
        QStringList paths;
        QString nameFilter;
    };
    void chooseFiles(Owner parent, FileMode mode, const QString &caption, const QString &dir,
                     const QString &filter, std::function<void(const FileSelection &)> finished);
    QString getSaveFileName(Owner parent, const QString &caption, const QString &dir,
                            const QString &filter,
                            Qt::WindowModality modality = Qt::WindowModal);
    // Delivers the selected directory after the modal picker closes.
    void chooseDirectory(Owner parent, const QString &caption, const QString &dir,
                         std::function<void(const QString &)> selected);
}

#endif
