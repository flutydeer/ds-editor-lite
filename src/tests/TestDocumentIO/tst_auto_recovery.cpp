#include "tst_document_io.h"
#include "ReplacementBlocker.h"

#include "Modules/AutoRecover/AutoRecoverStore.h"

#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUuid>
#include <QtTest/QTest>

namespace {
    // Keeps every AutoRecover call of one test inside its own application data root.
    class ScopedDataRoot final {
    public:
        explicit ScopedDataRoot(const QString &path)
            : m_previous(qgetenv("DSEL_TEST_DATA_ROOT")) {
            qputenv("DSEL_TEST_DATA_ROOT", path.toUtf8());
        }
        ~ScopedDataRoot() {
            if (m_previous.isEmpty())
                qunsetenv("DSEL_TEST_DATA_ROOT");
            else
                qputenv("DSEL_TEST_DATA_ROOT", m_previous);
        }
        ScopedDataRoot(const ScopedDataRoot &) = delete;
        ScopedDataRoot &operator=(const ScopedDataRoot &) = delete;

    private:
        QByteArray m_previous;
    };

    QByteArray projectContent() {
        AppModel model;
        return QJsonDocument(TestSupport::projectSnapshot(model)).toJson(QJsonDocument::Compact);
    }

    AutoRecover::BackupMetadata metadataFor(const QString &backupId, const QString &originalPath) {
        AutoRecover::BackupMetadata metadata;
        metadata.backupId = backupId;
        metadata.originalPath = originalPath;
        metadata.writtenAt = QDateTime::currentDateTime();
        return metadata;
    }

    // Records the fingerprint the project file has right now, as the editor does at a save point.
    void recordBaseline(AutoRecover::BackupMetadata &metadata, const QString &filePath) {
        metadata.setBaseline(FileSystem::FileVersion::read(filePath));
        QVERIFY(metadata.hasBaseline);
    }

    void writeFile(const QString &path, const QByteArray &content) {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(file.errorString()));
        QCOMPARE(file.write(content), content.size());
    }

    QByteArray readFile(const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
    }

    QString newBackupId() {
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    void storeBackup(const AutoRecover::BackupMetadata &metadata, const QByteArray &content) {
        QString error;
        QVERIFY2(AutoRecover::writeBackup(metadata, content, &error), qPrintable(error));
    }
}

void DocumentIOTests::unnamedBackupIsRecoverableWithoutPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());

    const auto metadata = metadataFor(newBackupId(), {});
    storeBackup(metadata, content);

#ifdef Q_OS_WIN
    {
        ReplacementBlocker exclusive(AutoRecover::metadataPath(metadata.backupId), 0);
        QVERIFY(exclusive.valid());
        QCOMPARE(AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays).unreadable, 1);
        QVERIFY(AutoRecover::pendingBackups().isEmpty());
        QCOMPARE(AutoRecover::storedBackupCount(), 1);
    }
#endif
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::Recoverable);
    QVERIFY(candidate.restorePath.isEmpty());
    QCOMPARE(candidate.metadata.backupId, metadata.backupId);
}

void DocumentIOTests::deletedOriginalFileKeepsRecordedPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Deleted.dspx"));

    const auto metadata = metadataFor(newBackupId(), originalPath);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::Recoverable);
    QCOMPARE(candidate.restorePath, originalPath);
}

void DocumentIOTests::unchangedFileIsNotOffered() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Saved.dspx"));
    writeFile(originalPath, content);

    const auto metadata = metadataFor(newBackupId(), originalPath);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.unchanged, 1);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(metadata.backupId)));
    QVERIFY(!QFileInfo::exists(AutoRecover::metadataPath(metadata.backupId)));
}

void DocumentIOTests::unchangedBaselineKeepsRecordedPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Untouched.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::Recoverable);
    QCOMPARE(candidate.restorePath, originalPath);
}

// A backup that cannot prove the file still holds the content it was encoded from must not claim
// the path: the user decides whether to keep the link when restoring.
void DocumentIOTests::backupWithoutBaselineDetachesRecoveredPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Unanchored.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    const auto metadata = metadataFor(newBackupId(), originalPath);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::FileModified);
    QVERIFY(candidate.restorePath.isEmpty());
    QCOMPARE(candidate.metadata.originalPath, originalPath);
}

void DocumentIOTests::legacyRecoveryFingerprintCannotAuthorizeOverwrite() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto originalPath = root.filePath(QStringLiteral("legacy.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));
    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    const auto snapshot = projectContent();
    storeBackup(metadata, snapshot);
    const auto marker = AutoRecover::metadataPath(metadata.backupId);
    auto json = QJsonDocument::fromJson(readFile(marker)).object();
    json.insert(QStringLiteral("baseline"),
                QJsonObject{
                    {QStringLiteral("size"),       metadata.baselineSize      },
                    {QStringLiteral("modifiedMs"), metadata.baselineModifiedMs}
    });
    writeFile(marker, QJsonDocument(json).toJson());

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QCOMPARE(candidate.state, AutoRecover::CandidateState::FileModified);
    QVERIFY(candidate.restorePath.isEmpty());
    QCOMPARE(readFile(AutoRecover::contentPath(metadata.backupId)), snapshot);
}

void DocumentIOTests::changedFileDetachesRecoveredPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Modified.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    storeBackup(metadata, content);
    // Preserve both the length and the timestamp of the original.
    const auto modified = QFileInfo(originalPath).lastModified();
    writeFile(originalPath, QByteArrayLiteral("[]"));
    QFile changed(originalPath);
    QVERIFY(changed.open(QIODevice::ReadWrite));
    QVERIFY(changed.setFileTime(modified, QFileDevice::FileModificationTime));
    changed.close();
    QCOMPARE(QFileInfo(originalPath).lastModified(), modified);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::FileModified);
    QVERIFY(candidate.restorePath.isEmpty());
    QCOMPARE(candidate.metadata.originalPath, originalPath);
}

void DocumentIOTests::pathOpenedElsewhereDetachesRecoveredPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Opened.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({originalPath}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    const auto &candidate = report.candidates.first();
    QVERIFY(candidate.state == AutoRecover::CandidateState::FileModified);
    QVERIFY(candidate.restorePath.isEmpty());
}

void DocumentIOTests::unreadableBackupIsHiddenButKept() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());

    const auto metadata = metadataFor(newBackupId(), {});
    storeBackup(metadata, QByteArrayLiteral("not a project"));

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.unreadable, 1);
    // The bytes are the only copy of the work, so they survive the judgment.
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(metadata.backupId)));

    const auto repeated = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(repeated.candidates.isEmpty());
    QCOMPARE(repeated.unreadable, 0);
}

void DocumentIOTests::unrecognizedMetadataPreservesOriginalFiles_data() {
    QTest::addColumn<QString>("field");
    QTest::addColumn<QJsonValue>("replacement");
    QTest::newRow("newer-editor") << QStringLiteral("schema")
                                  << QJsonValue(AutoRecover::kMetadataSchema + 1);
    QTest::newRow("invalid-schema") << QStringLiteral("schema") << QJsonValue("unknown");
    QTest::newRow("missing-schema")
        << QStringLiteral("schema") << QJsonValue(QJsonValue::Undefined);
    QTest::newRow("mismatched-id") << QStringLiteral("backupId") << QJsonValue(newBackupId());
    QTest::newRow("mismatched-size") << QStringLiteral("contentSize") << QJsonValue(1);
    QTest::newRow("invalid-date") << QStringLiteral("writtenAt") << QJsonValue("incomplete");
    QTest::newRow("truncated-json") << QString() << QJsonValue();
}

void DocumentIOTests::unrecognizedMetadataPreservesOriginalFiles() {
    QFETCH(QString, field);
    QFETCH(QJsonValue, replacement);
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    auto metadata = metadataFor(newBackupId(), {});
    metadata.writtenAt = QDateTime::currentDateTime().addDays(-40);
    storeBackup(metadata, content);
    QCOMPARE(AutoRecover::scan({}, 0).candidates.size(), 1);

    const auto path = AutoRecover::metadataPath(metadata.backupId);
    auto bytes = readFile(path);
    QVERIFY(!bytes.isEmpty());
    if (field.isEmpty()) {
        bytes.truncate(bytes.size() / 2);
    } else {
        auto json = QJsonDocument::fromJson(bytes).object();
        json.insert(field, replacement);
        bytes = QJsonDocument(json).toJson();
    }
    writeFile(path, bytes);

    // A timestamp in a record we cannot trust must not expire the user's only copy.
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.unreadable, 1);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());
    QCOMPARE(AutoRecover::storedBackupCount(), 1);
    QCOMPARE(readFile(AutoRecover::contentPath(metadata.backupId)), content);
    QCOMPARE(readFile(path), bytes);
}

void DocumentIOTests::scanBetweenSnapshotAndMetadataPublicationKeepsContent() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const ScopedDataRoot dataRoot(root.path());
    QVERIFY(AutoRecover::ensureDirectory());
    auto metadata = metadataFor(newBackupId(), {});
    const auto content = projectContent();
    const auto path = AutoRecover::contentPath(metadata.backupId);
    writeFile(path, content);

    const auto inFlight = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(inFlight.candidates.isEmpty());
    QCOMPARE(readFile(path), content);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());

    metadata.contentSize = content.size();
    QString error;
    QVERIFY2(AutoRecover::writeMetadata(metadata, &error), qPrintable(error));
    const auto committed = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(committed.candidates.size(), 1);
    QCOMPARE(committed.candidates.first().metadata.backupId, metadata.backupId);
}

void DocumentIOTests::recoveryCleanupOnlyDeletesConfirmedSnapshots() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    auto future = metadataFor(newBackupId(), {});
    future.schema = AutoRecover::kMetadataSchema + 1;
    storeBackup(future, content);
    const auto orphan = newBackupId();
    writeFile(AutoRecover::contentPath(orphan), content);
    const auto confirmed = AutoRecover::storedBackupIds();
    QCOMPARE(confirmed, (QSet<QString>{future.backupId, orphan}));

    const auto newer = metadataFor(newBackupId(), {});
    storeBackup(newer, content);
    QVERIFY(AutoRecover::removeBackups(confirmed).isEmpty());
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(future.backupId)));
    QVERIFY(!QFileInfo::exists(AutoRecover::metadataPath(future.backupId)));
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(orphan)));
    QCOMPARE(readFile(AutoRecover::contentPath(newer.backupId)), content);
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    QCOMPARE(report.candidates.first().metadata.backupId, newer.backupId);
}

void DocumentIOTests::leftoverMetadataIsRemoved() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());

    const auto metadata = metadataFor(newBackupId(), {});
    auto future = metadataFor(newBackupId(), {});
    future.schema = AutoRecover::kMetadataSchema + 1;
    QString error;
    QVERIFY2(AutoRecover::writeMetadata(metadata, &error), qPrintable(error));
    QVERIFY2(AutoRecover::writeMetadata(future, &error), qPrintable(error));

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.discarded, 1);
    QVERIFY(!QFileInfo::exists(AutoRecover::metadataPath(metadata.backupId)));
    QVERIFY(QFileInfo::exists(AutoRecover::metadataPath(future.backupId)));
}

// A crash between committing a snapshot and removing the one it replaces leaves two files of one
// session. The newer content contains every edit of the older one, so it may replace it.
void DocumentIOTests::newerSnapshotOfTheSameSessionReplacesTheOlderBackup() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Repeated.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto older = metadataFor(newBackupId(), originalPath);
    recordBaseline(older, originalPath);
    older.sessionId = QStringLiteral("session-a");
    older.writtenAt = QDateTime::currentDateTime().addSecs(-3600);
    auto newer = metadataFor(newBackupId(), originalPath);
    recordBaseline(newer, originalPath);
    newer.sessionId = older.sessionId;
    storeBackup(older, content);
    storeBackup(newer, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    QCOMPARE(report.candidates.first().metadata.backupId, newer.backupId);
    QCOMPARE(report.duplicates, 1);
    QCOMPARE(report.detached, 0);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(older.backupId)));
}

// A backup from another session is a different history of the same file: the newer one cannot prove
// it contains the older one's edits, so both are offered and only the newest keeps the path.
void DocumentIOTests::independentSessionsKeepBothBackupsForOneFile() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto deferredContent = projectContent();
    QVERIFY(!deferredContent.isEmpty());
    auto laterContent = deferredContent;
    laterContent.append('\n');
    const auto originalPath = root.filePath(QStringLiteral("Deferred.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto deferred = metadataFor(newBackupId(), originalPath);
    recordBaseline(deferred, originalPath);
    deferred.sessionId = QStringLiteral("session-a");
    deferred.writtenAt = QDateTime::currentDateTime().addSecs(-3600);
    auto later = metadataFor(newBackupId(), originalPath);
    recordBaseline(later, originalPath);
    later.sessionId = QStringLiteral("session-b");
    storeBackup(deferred, deferredContent);
    storeBackup(later, laterContent);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 2);
    QCOMPARE(report.duplicates, 0);
    QCOMPARE(report.detached, 1);
    QCOMPARE(report.candidates.at(0).metadata.backupId, later.backupId);
    QVERIFY(report.candidates.at(0).state == AutoRecover::CandidateState::Recoverable);
    QCOMPARE(report.candidates.at(0).restorePath, originalPath);
    QCOMPARE(report.candidates.at(1).metadata.backupId, deferred.backupId);
    QVERIFY(report.candidates.at(1).state == AutoRecover::CandidateState::FileModified);
    QVERIFY(report.candidates.at(1).restorePath.isEmpty());
    // The deferred content is the only copy of the earlier work, so it survives the scan.
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(deferred.backupId)));
}

// Backups written before the session id existed cannot prove a shared lineage either.
void DocumentIOTests::backupsWithoutSessionAreKeptForTheSameFile() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Legacy.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto older = metadataFor(newBackupId(), originalPath);
    recordBaseline(older, originalPath);
    older.writtenAt = QDateTime::currentDateTime().addSecs(-3600);
    auto newer = metadataFor(newBackupId(), originalPath);
    recordBaseline(newer, originalPath);
    storeBackup(older, content);
    storeBackup(newer, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 2);
    QCOMPARE(report.duplicates, 0);
    QCOMPARE(report.detached, 1);
    QVERIFY(QFileInfo::exists(AutoRecover::contentPath(older.backupId)));
}

void DocumentIOTests::recoveryQuotaOnlyEvictsRecognizedBackups() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    const auto newest = metadataFor(newBackupId(), {});
    auto oldest = metadataFor(newBackupId(), {});
    oldest.writtenAt = newest.writtenAt.addSecs(-3600);
    auto future = metadataFor(newBackupId(), {});
    future.schema = AutoRecover::kMetadataSchema + 1;
    storeBackup(oldest, content);
    storeBackup(newest, content);
    storeBackup(future, content);

    const auto report = AutoRecover::scan({}, 0, content.size());
    QCOMPARE(report.candidates.size(), 1);
    QCOMPARE(report.candidates.first().metadata.backupId, newest.backupId);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(oldest.backupId)));
    QCOMPARE(readFile(AutoRecover::contentPath(future.backupId)), content);
    QVERIFY(QFileInfo::exists(AutoRecover::metadataPath(future.backupId)));
}

void DocumentIOTests::startupCleanupExcludesLiveAndAdoptedSnapshots() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    const auto path = root.filePath(QStringLiteral("open.dspx"));
    writeFile(path, QByteArrayLiteral("{}"));

    // The new writer may not yet have received its successful publication callback.
    auto current = metadataFor(newBackupId(), path);
    current.sessionId = AutoRecover::newSessionId();
    current.writtenAt = QDateTime::currentDateTime().addDays(-40);
    storeBackup(current, content);
    auto adopted = metadataFor(newBackupId(), {});
    adopted.sessionId = newBackupId();
    storeBackup(adopted, content);
    auto previous = metadataFor(newBackupId(), path);
    previous.sessionId = newBackupId();
    previous.writtenAt = QDateTime::currentDateTime().addDays(-1);
    storeBackup(previous, content);

    const auto report = AutoRecover::scan({path}, AutoRecover::kDefaultRetentionDays,
                                          content.size(), {adopted.backupId});
    QCOMPARE(report.expired, 0);
    QCOMPARE(report.candidates.size(), 1);
    QCOMPARE(report.candidates.first().metadata.backupId, previous.backupId);
    QVERIFY(report.candidates.first().restorePath.isEmpty());
    const auto all = AutoRecover::storedBackupIds();
    QCOMPARE(all, (QSet<QString>{current.backupId, adopted.backupId, previous.backupId}));

    const auto cleanup = AutoRecover::scan({}, 0, 0, {adopted.backupId});
    QVERIFY(cleanup.candidates.isEmpty());
    QCOMPARE(readFile(AutoRecover::contentPath(current.backupId)), content);
    QCOMPARE(readFile(AutoRecover::contentPath(adopted.backupId)), content);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(previous.backupId)));
    // Turning recovery off after confirmation is an explicit deletion, including live copies.
    QVERIFY(AutoRecover::removeBackups(all).isEmpty());
    QVERIFY(AutoRecover::storedBackupIds().isEmpty());
}

void DocumentIOTests::expiredBackupIsRemoved() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());

    auto metadata = metadataFor(newBackupId(), {});
    metadata.writtenAt = QDateTime::currentDateTime().addDays(-40);
    storeBackup(metadata, content);

#ifdef Q_OS_WIN
    {
        const auto path = AutoRecover::contentPath(metadata.backupId);
        ReplacementBlocker lock(path);
        QVERIFY(lock.valid());
        const auto blocked = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
        QCOMPARE(blocked.expired, 0);
        QCOMPARE(blocked.removalFailures, QStringList{path});
        QVERIFY(QFileInfo::exists(AutoRecover::metadataPath(metadata.backupId)));
    }
#endif
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.expired, 1);
    QVERIFY(report.removalFailures.isEmpty());
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(metadata.backupId)));
}

void DocumentIOTests::restoringRechecksTheOriginalFileFingerprint() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Edited.dspx"));
    writeFile(originalPath, content);

    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    storeBackup(metadata, content);

    AutoRecover::RecoveryCandidate candidate;
    candidate.metadata = metadata;
    candidate.restorePath = originalPath;
    QCOMPARE(AutoRecover::restorablePath(candidate), originalPath);

    // Another program rewrites the file while the recovery dialog waits for an answer.
    writeFile(originalPath, QByteArray(content.size(), ' '));
    QVERIFY(AutoRecover::restorablePath(candidate).isEmpty());

    // A file that disappeared keeps its path: writing the recovered document there loses nothing.
    QVERIFY(QFile::remove(originalPath));
    QCOMPARE(AutoRecover::restorablePath(candidate), originalPath);

    // A path that cannot be inspected as a regular file is not an absent destination.
    QVERIFY(QDir().mkdir(originalPath));
    QVERIFY(AutoRecover::restorablePath(candidate).isEmpty());
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    QVERIFY(report.candidates.first().restorePath.isEmpty());
}

void DocumentIOTests::hiddenBackupStillRequiresTheDeletionConfirmation() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());

    const auto metadata = metadataFor(newBackupId(), {});
    storeBackup(metadata, QByteArrayLiteral("not a project"));

    // The parser cannot read it, so it is hidden from the recovery dialog instead of deleted.
    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.unreadable, 1);
    QVERIFY(AutoRecover::pendingBackups().isEmpty());
    // Hidden snapshot content is also subject to the deletion confirmation.
    QCOMPARE(AutoRecover::storedBackupCount(), 1);

    // An empty file contains no project data.
    writeFile(AutoRecover::contentPath(newBackupId()), {});
    QCOMPARE(AutoRecover::storedBackupCount(), 1);
}
