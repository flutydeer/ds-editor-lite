#pragma once

#include "Controller/DocumentWorkflow/DocumentWorkflowController.h"
#include "Modules/AutoRecover/AutoRecoverStore.h"

#include <QPointer>
#include <QStringList>
#include <list>
#include <memory>

class AppContext;
class AutoRecoverScanTask;
class DocumentRecoveryDialog;
class MainWindow;
class MainMenuView;
class WindowPlacement;

namespace Automation {
    struct PublicAutomationHostServices;
}

class DocumentWindowManager final : public QObject {
    Q_OBJECT
public:
    enum class LastWindowBehavior { Quit, KeepRunning };
#ifdef Q_OS_MACOS
    static constexpr auto platformLastWindowBehavior = LastWindowBehavior::KeepRunning;
#else
    static constexpr auto platformLastWindowBehavior = LastWindowBehavior::Quit;
#endif
    explicit DocumentWindowManager(AppContext &process,
                                   LastWindowBehavior behavior = platformLastWindowBehavior);
    ~DocumentWindowManager() override;
    static DocumentWindowManager *instance();

    struct Document {
        AppContext *context;
        std::unique_ptr<AppContext> ownedContext;
        std::unique_ptr<MainWindow> window;
        std::unique_ptr<WindowPlacement> placement;
        QString openingPath;
        Automation::TaskId openingTask;
        bool closing = false;
        ~Document();
    };

    Document &createDocument();

    const auto &documents() const {
        return m_documents;
    }

    Document *find(const Automation::DocumentId &id) const;
    Document *find(const AppContext *context) const;
    Document *findPath(const QString &path, const AppContext *except = nullptr) const;
    Document *active() const;
    void activateApplication();
    void activate(Document &document) const;
    void open(const QStringList &paths, Document *firstTarget = nullptr);
    // Offers the recovery backups left behind by an abnormal exit. The scan waits until every
    // document finished its startup load, so the dialog never covers the project the user asked
    // for on the command line.
    void offerRecoveredDocuments();
    // Stop offers and pending writes before removing backups after an explicit opt-out.
    [[nodiscard]] static QStringList clearRecoveryBackups(const QSet<QString> &confirmedIds);
    // True while the window that hosts this document is being closed. Unlike find(), this also
    // reports the document that is already leaving, which is when a recovery snapshot must stop.
    [[nodiscard]] bool documentClosing(const AppContext *context) const;
    enum class CloseTarget { Project, MainWindow };
    bool close(Document &document, TerminationSavePolicy policy,
               CloseTarget target = CloseTarget::Project);
    TerminationRequestResult terminate(TerminationMode mode, TerminationSavePolicy policy);

    bool terminating() const {
        return m_terminating;
    }
    bool keepsRunningWithoutWindows() const {
        return m_lastWindowBehavior == LastWindowBehavior::KeepRunning;
    }

    void configureAutomation(Automation::PublicAutomationHostServices &services);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool reserveOpeningPath(Document &document, const QString &path);
    bool isLastProject(const Document &document) const;
    bool confirmClose(Document &document, TerminationSavePolicy policy,
                      const QString &progress = {});
    void tryOfferRecovery();
    void onRecoveryScanFinished(AutoRecoverScanTask *task);
    void presentRecovery(const QList<AutoRecover::RecoveryCandidate> &candidates);
    void restoreDocuments(const QList<AutoRecover::RecoveryCandidate> &candidates);
    void retire(Document &document);
    void releaseRetired(Document *document);
    void saveWindowGeometry(const QByteArray &main, const QByteArray &detached);
    AppContext &m_process;
    const LastWindowBehavior m_lastWindowBehavior;
    std::unique_ptr<MainMenuView> m_applicationMenu;
    std::list<std::unique_ptr<Document>> m_documents;
    Document *m_active = nullptr;
    bool m_terminating = false;
    bool m_windowless = false;
    int m_nextWindowNumber = 1;
    enum class RecoveryOffer { Idle, WaitingForDocuments, Scanning, Finished };
    RecoveryOffer m_recoveryOffer = RecoveryOffer::Idle;
    QPointer<DocumentRecoveryDialog> m_recoveryDialog;
};
