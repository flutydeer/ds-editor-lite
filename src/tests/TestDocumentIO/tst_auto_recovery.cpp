#include "tst_document_io.h"

#include "Modules/AutoRecover/AutoRecoverStore.h"

#include <lite/ProjectModel/AppModel/AppModel.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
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
            AutoRecover::removeAll();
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
        const QFileInfo file(filePath);
        metadata.hasBaseline = true;
        metadata.baselineSize = file.size();
        metadata.baselineModifiedMs = file.lastModified().toMSecsSinceEpoch();
    }

    void writeFile(const QString &path, const QByteArray &content) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return;
        file.write(content);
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

void DocumentIOTests::changedFileDetachesRecoveredPath() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Modified.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto metadata = metadataFor(newBackupId(), originalPath);
    recordBaseline(metadata, originalPath);
    // The file must look like it was written again after the backup was taken.
    metadata.baselineSize -= 1;
    storeBackup(metadata, content);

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

void DocumentIOTests::leftoverMetadataIsRemoved() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());

    const auto metadata = metadataFor(newBackupId(), {});
    QString error;
    QVERIFY2(AutoRecover::writeMetadata(metadata, &error), qPrintable(error));

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.discarded, 1);
    QVERIFY(!QFileInfo::exists(AutoRecover::metadataPath(metadata.backupId)));
}

void DocumentIOTests::newestBackupWinsForSameFile() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());
    const auto originalPath = root.filePath(QStringLiteral("Repeated.dspx"));
    writeFile(originalPath, QByteArrayLiteral("{}"));

    auto older = metadataFor(newBackupId(), originalPath);
    recordBaseline(older, originalPath);
    older.writtenAt = QDateTime::currentDateTime().addSecs(-3600);
    auto newer = metadataFor(newBackupId(), originalPath);
    recordBaseline(newer, originalPath);
    storeBackup(older, content);
    storeBackup(newer, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QCOMPARE(report.candidates.size(), 1);
    QCOMPARE(report.candidates.first().metadata.backupId, newer.backupId);
    QCOMPARE(report.duplicates, 1);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(older.backupId)));
}

void DocumentIOTests::expiredBackupIsRemoved() {
    QTemporaryDir root;
    const ScopedDataRoot dataRoot(root.path());
    const auto content = projectContent();
    QVERIFY(!content.isEmpty());

    auto metadata = metadataFor(newBackupId(), {});
    metadata.writtenAt = QDateTime::currentDateTime().addDays(-40);
    storeBackup(metadata, content);

    const auto report = AutoRecover::scan({}, AutoRecover::kDefaultRetentionDays);
    QVERIFY(report.candidates.isEmpty());
    QCOMPARE(report.expired, 1);
    QVERIFY(!QFileInfo::exists(AutoRecover::contentPath(metadata.backupId)));
}
