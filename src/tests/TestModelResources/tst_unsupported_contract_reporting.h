#pragma once

#include <QObject>

class UnsupportedContractReportingTest final : public QObject {
    Q_OBJECT

private slots:
    void installedAnalyzerWithUnsupportedContractIsReported();
};
