#include "AutoRecoverScheduler.h"

#include "AppContext.h"
#include "AutoRecoverWriteTask.h"
#include "Automation/CoreRuntime.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppOptions/Options/GeneralOption.h"
#include "Model/AppStatus/AppStatus.h"
#include "Modules/ProjectConverters/DspxProjectConverterUi.h"
#include "UI/Window/DocumentWindowManager.h"

#include <lite/History/HistoryManager.h>
#include <lite/ProductMetadata.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/Tasking/TaskManager.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QUuid>

#include <opendspx/serializer/serializer.h>

#include <sstream>

namespace {
    Q_LOGGING_CATEGORY(lcAutoRecoverScheduler, "ds-editor-lite.autorecover.scheduler")

    // An encode that costs more than this doubles the following interval, up to the ceiling: a
    // large project is backed up less often instead of stalling the editor every interval.
    constexpr int kSlowEncodeMs = 200;
    constexpr int kMaxSnapshotIntervalMs = 30 * 60 * 1000;
}

AutoRecoverScheduler::AutoRecoverScheduler(AppContext *context, QObject *parent)
    : QObject(parent), m_context(context) {
    m_armTimer.setSingleShot(true);
    m_idleTimer.setSingleShot(true);
    connect(&m_armTimer, &QTimer::timeout, this, &AutoRecoverScheduler::onArmTimeout);
    if (auto *history = m_context->m_historyManager) {
        connect(history, &HistoryManager::undoRedoChanged, this,
                &AutoRecoverScheduler::onHistoryChanged);
        connect(history, &HistoryManager::savePointChanged, this,
                &AutoRecoverScheduler::onHistoryChanged);
    }
    if (m_context->m_appOptions != nullptr) {
        // History signals alone cannot recover a document whose work became unsaved while the
        // option was off: switching it back on has to arm the snapshots that are missing.
        connect(m_context->m_appOptions, &AppOptions::optionsChanged, this,
                [this](const AppOptionsGlobal::Option option) {
                    if (option != AppOptionsGlobal::General && option != AppOptionsGlobal::All)
                        return;
                    if (!canSchedule()) {
                        m_armTimer.stop();
                        return;
                    }
                    if (isDirty() && !m_armTimer.isActive())
                        armTimer(currentDelayMs());
                });
    }
    onHistoryChanged();
}

AutoRecoverScheduler::~AutoRecoverScheduler() {
    m_armTimer.stop();
    m_idleTimer.stop();
    // An obsolete write must not publish its files after this scheduler is gone. The current
    // backup is left alone: the close path already asked the user and discarded or saved.
    if (m_write != nullptr)
        m_write->requestDiscard();
}

QString AutoRecoverScheduler::backupId() const {
    return m_backupId;
}

void AutoRecoverScheduler::setTimings(const int firstSnapshotDelayMs, const int snapshotIntervalMs,
                                      const int quietMs) {
    m_firstSnapshotDelayMs = firstSnapshotDelayMs;
    m_snapshotIntervalMs = snapshotIntervalMs;
    m_quietMs = quietMs;
}

void AutoRecoverScheduler::discardBackup() {
    m_armTimer.stop();
    if (m_write != nullptr)
        m_write->requestDiscard();
    AutoRecover::removeBackup(m_backupId);
    AutoRecover::removeBackup(m_supersededBackupId);
    m_backupId.clear();
    m_supersededBackupId.clear();
    m_firstSnapshotPending = true;
    m_backoffFactor = 1;
    // A document that is still dirty needs its backup back once the caller's reason for dropping
    // it is over, e.g. when the switch was turned off and on again.
    if (isDirty() && canSchedule())
        armTimer(currentDelayMs());
}

bool AutoRecoverScheduler::isDirty() const {
    const auto *history = m_context->m_historyManager;
    return history != nullptr && !history->isOnSavePoint();
}

bool AutoRecoverScheduler::canSchedule() const {
    const auto *runtime = m_context->m_coreRuntime.get();
    if (runtime == nullptr || runtime->shutdownCommitted())
        return false;
    // The switch belongs to the general page options, which every document shares.
    if (m_context->m_appOptions == nullptr || m_context->m_appOptions->general() == nullptr ||
        !m_context->m_appOptions->general()->autoRecoveryEnabled)
        return false;
    return true;
}

bool AutoRecoverScheduler::documentBlocked() const {
    if (const auto *runtime = m_context->m_coreRuntime.get()) {
        if (runtime->documentBusy(runtime->documentVersion().documentId))
            return true;
    }
    if (auto *manager = DocumentWindowManager::instance())
        return manager->terminating() || manager->documentClosing(m_context);
    return false;
}

int AutoRecoverScheduler::currentDelayMs() const {
    if (m_firstSnapshotPending)
        return m_firstSnapshotDelayMs;
    return qMin(m_snapshotIntervalMs * m_backoffFactor, kMaxSnapshotIntervalMs);
}

void AutoRecoverScheduler::onHistoryChanged() {
    // Editing only feeds the quiet timer. The snapshot itself comes from the arm timer, so the
    // write rate stays bounded no matter how fast the history changes.
    m_idleTimer.start(m_quietMs);

    if (!isDirty()) {
        discardBackup();
        QTimer::singleShot(0, this, &AutoRecoverScheduler::refreshBaseline);
        return;
    }
    // Arm even while the document is busy: a restore commits its dirty history in the middle of
    // the workflow, and no later signal would start the first backup otherwise.
    if (canSchedule() && !m_armTimer.isActive())
        armTimer(currentDelayMs());
}

void AutoRecoverScheduler::armTimer(const int delayMs) {
    m_armTimer.start(qMax(delayMs, 0));
}

void AutoRecoverScheduler::onArmTimeout() {
    if (!isDirty() || !canSchedule())
        return;
    // Everything below is temporary: an exit prompt, a replacement or a long task all end, and a
    // single-shot timer that returns here would leave the unsaved work unprotected for the rest of
    // the session if the user goes on after cancelling.
    if (m_write != nullptr || documentBlocked()) {
        // The previous publication is still running, or the document is not writable right now.
        armTimer(m_quietMs);
        return;
    }
    if (m_idleTimer.isActive()) {
        // The user is still editing. Defer until the burst stops instead of encoding mid-burst.
        armTimer(m_quietMs);
        return;
    }
    takeSnapshot();
}

void AutoRecoverScheduler::refreshBaseline() {
    const auto *runtime = m_context->m_coreRuntime.get();
    if (runtime == nullptr || isDirty())
        return;
    captureBaseline();
}

void AutoRecoverScheduler::captureBaseline() {
    m_baselinePath.clear();
    m_hasBaseline = false;
    const auto *runtime = m_context->m_coreRuntime.get();
    if (runtime == nullptr)
        return;
    const auto &path = runtime->documentPath();
    if (path.isEmpty())
        return;
    const QFileInfo file(path);
    if (!file.isFile())
        return;
    m_baselinePath = path;
    m_hasBaseline = true;
    m_baselineSize = file.size();
    m_baselineModifiedMs = file.lastModified().toMSecsSinceEpoch();
}

void AutoRecoverScheduler::takeSnapshot() {
    auto *runtime = m_context->m_coreRuntime.get();
    if (runtime == nullptr)
        return;
    const auto path = runtime->documentPath();
    // A fresh identity per snapshot: the previous backup stays readable until the new one is
    // committed, so an interrupted write can never leave the document without any backup.
    m_supersededBackupId = m_backupId;
    m_backupId = QUuid::createUuid().toString(QUuid::WithoutBraces);

    QElapsedTimer timer;
    timer.start();
    DspxProjectConverterUi converter(m_context->m_appStatus->loopSettings);
    const auto project = converter.encodeProject(path, m_context->m_appModel);
    opendspx::SerializationErrorList errors;
    std::stringstream stream(std::ios::out);
    // Recovery keeps whatever the model currently encodes, including a draft that the strict save
    // validation would reject: the user's work matters more than the file being publishable.
    opendspx::Serializer::serialize(stream, project, errors, {});
    const auto content = QByteArray::fromStdString(stream.str());
    m_encodeCostMs = static_cast<int>(timer.elapsed());

    AutoRecover::BackupMetadata metadata;
    metadata.backupId = m_backupId;
    metadata.originalPath = path;
    metadata.writtenAt = QDateTime::currentDateTime();
    metadata.appVersion = QString::fromLatin1(LiteProductMetadata::Version);
    metadata.contentSize = content.size();
    if (m_hasBaseline && m_baselinePath == path) {
        metadata.hasBaseline = true;
        metadata.baselineSize = m_baselineSize;
        metadata.baselineModifiedMs = m_baselineModifiedMs;
    }
    if (!errors.empty())
        metadata.validationError = QStringLiteral("%1 serialization error(s)").arg(errors.size());
    if (const auto document =
            runtime->documents().getDocument(runtime->documentVersion().documentId)) {
        metadata.projectName = document.get().projectName;
    }
    if (metadata.projectName.isEmpty() && !path.isEmpty())
        metadata.projectName = QFileInfo(path).completeBaseName();

    auto *task = new AutoRecoverWriteTask(metadata, content);
    m_write = task;
    connect(task, &Task::finished, this, [this, task] { onWriteFinished(task); });
    // The publication can outlive this scheduler during teardown, so the application object owns
    // the removal as well and the task is never leaked.
    connect(task, &Task::finished, QCoreApplication::instance(), [task] {
        taskManager->removeTask(task);
        task->deleteLater();
    });
    taskManager->addTask(task);
    taskManager->startTask(task);
}

void AutoRecoverScheduler::onWriteFinished(AutoRecoverWriteTask *task) {
    if (m_write == task)
        m_write = nullptr;
    if (task->discarded()) {
        qCDebug(lcAutoRecoverScheduler) << "obsolete backup discarded after writing";
        return;
    }
    if (!task->success()) {
        qCWarning(lcAutoRecoverScheduler) << "failed to write recovery backup:" << task->error();
        // The backup written earlier is still the best copy available.
        m_backupId = m_supersededBackupId;
        m_supersededBackupId.clear();
    } else {
        m_firstSnapshotPending = false;
        AutoRecover::removeBackup(m_supersededBackupId);
        m_supersededBackupId.clear();
        emit backupWritten(task->backupId());
    }

    if (m_encodeCostMs > kSlowEncodeMs && m_snapshotIntervalMs > 0) {
        const auto ceiling = qMax(1, kMaxSnapshotIntervalMs / m_snapshotIntervalMs);
        m_backoffFactor = qMin(m_backoffFactor * 2, ceiling);
        qCDebug(lcAutoRecoverScheduler) << "slowing recovery snapshots:" << m_encodeCostMs << "ms";
    } else {
        m_backoffFactor = 1;
    }

    if (isDirty() && canSchedule() && !m_armTimer.isActive())
        armTimer(currentDelayMs());
}
