// Test that an installed analyzer package whose contract this build cannot host is reported with
// a reason instead of vanishing from the analyzer list.

#include "tst_unsupported_contract_reporting.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <QCoreApplication>
#include <QScopeGuard>
#include <QtTest>

#include <lite/Core/SingletonRegistry.h>

#include <otter/Api/Tempo/1/TempoApiL1.h>

#include "SynthrtEngine.h"

namespace fs = std::filesystem;

namespace {

    void writeFile(const fs::path &path, const std::string &text) {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out << text;
    }

    /// Manifest declaring one inference contribution.
    std::string manifestOf(const std::string &id, const std::string &contributionId) {
        return "{\n"
               "    \"$version\": \"1.0\",\n"
               "    \"id\": \"" +
               id +
               "\",\n"
               "    \"version\": \"0.1.0.0\",\n"
               "    \"compatVersion\": \"0.1.0.0\",\n"
               "    \"runtimeLevel\": 1,\n"
               "    \"contributions\": {\n"
               "        \"inference\": [\n"
               "            {\n"
               "                \"id\": \"" +
               contributionId +
               "\",\n"
               "                \"path\": \"./inferences/" +
               contributionId +
               "/inference.json\"\n"
               "            }\n"
               "        ]\n"
               "    }\n"
               "}\n";
    }

    /// A hosted contract, so the supported package must stay silent.
    std::string f0Declaration() {
        return "{\n"
               "    \"interface\": \"" +
               lite::synthrt::f0Contract().toStdString() +
               "\",\n"
               "    \"level\": 1,\n"
               "    \"variant\": \"rmvpe\",\n"
               "    \"name\": \"RMVPE\",\n"
               "    \"exports\": {\n"
               "        \"sampleRate\": 16000,\n"
               "        \"channelCount\": 1,\n"
               "        \"interval\": 0.01,\n"
               "        \"maxSegmentDuration\": 60\n"
               "    },\n"
               "    \"configuration\": {\n"
               "        \"model\": \"../../model.onnx\"\n"
               "    }\n"
               "}\n";
    }

    /// A contract outside the supported table. The deployed beatthis interpreter accepts the
    /// declaration, so the package loads and stays installed.
    std::string tempoDeclaration() {
        return "{\n"
               "    \"interface\": \"" +
               otter::Api::Tempo::L1::Contract.interfaceId() +
               "\",\n"
               "    \"level\": 1,\n"
               "    \"variant\": \"beatthis\",\n"
               "    \"name\": \"Beat This\",\n"
               "    \"exports\": {\n"
               "        \"sampleRate\": 22050,\n"
               "        \"channelCount\": 1\n"
               "    },\n"
               "    \"configuration\": {\n"
               "        \"model\": \"../../model.onnx\",\n"
               "        \"frames\": 1500,\n"
               "        \"border\": 6,\n"
               "        \"samples\": 662083,\n"
               "        \"hop\": 441,\n"
               "        \"reflectPad\": 512,\n"
               "        \"fps\": 50.0,\n"
               "        \"maxpoolWidth\": 7,\n"
               "        \"minLogit\": 0.0,\n"
               "        \"dedupWidth\": 1\n"
               "    }\n"
               "}\n";
    }

    void writePackage(const fs::path &root, const std::string &directory, const std::string &id,
                      const std::string &contributionId, const std::string &declaration) {
        const fs::path package = root / directory;
        writeFile(package / "desc.json", manifestOf(id, contributionId));
        writeFile(package / "inferences" / contributionId / "inference.json", declaration);
        // Declare a model path that exists without supplying executable weights.
        writeFile(package / "model.onnx", "not a model\n");
    }

}

void UnsupportedContractReportingTest::installedAnalyzerWithUnsupportedContractIsReported() {
    const fs::path fixture =
        fs::temp_directory_path() /
        ("dsh-unsupported-contract-" + std::to_string(QCoreApplication::applicationPid()));
    fs::remove_all(fixture);
    const auto clearFixture = qScopeGuard([&fixture] {
        std::error_code ignored;
        fs::remove_all(fixture, ignored);
    });
    const fs::path scanRoot = fixture / "packages";
    const fs::path tempoPackage = scanRoot / "otter-tempo";

    writePackage(scanRoot, "otter-tempo", "otter/tempo", "tempo", tempoDeclaration());
    writePackage(scanRoot, "otter-rmvpe", "otter/rmvpe", "f0", f0Declaration());

    const fs::path runtimePath = SynthrtEngine::defaultRuntimePath();
    if (!fs::is_directory(runtimePath)) {
        QSKIP("no ONNX Runtime deployed next to the tests; build the DsEditorLite target first");
    }

    auto *engine = SingletonRegistry::create<SynthrtEngine>(nullptr);
    QVERIFY(engine != nullptr);
    const auto destroyEngine = qScopeGuard([&engine] {
        engine->shutdown();
        SingletonRegistry::destroy(engine);
    });
    QVERIFY2(engine->initialize({QString::fromStdString(scanRoot.string())}, {},
                                QStringLiteral("CPU"), -1, SynthrtEngine::defaultPluginRoot(),
                                runtimePath),
             "the engine should initialize");
    QVERIFY(engine->initialized());

    std::vector<lite::synthrt::PackageProblem> problems;
    std::vector<lite::synthrt::PackageEntry> packages;
    const auto refreshed = engine->refreshVoicebanks({scanRoot}, &problems,
                                                     SynthrtEngine::RescanMode::Reload, &packages);
    QVERIFY2(
        bool(refreshed),
        qPrintable(refreshed ? QString{} : QString::fromStdString(refreshed.error().message())));

    // The package stays installed and listed.
    const auto listed = std::find_if(packages.begin(), packages.end(),
                                     [](const auto &entry) { return entry.id == "otter/tempo"; });
    QVERIFY2(listed != packages.end(), "the unsupported analyzer package should stay listed");

    // Its contribution is not offered as an analyzer, because this build hosts only F0 and Note.
    QVERIFY(engine->analyzers().size() == 1);

    // The installed package is reported with the contract that this build is missing.
    const auto tempoProblem =
        std::find_if(problems.begin(), problems.end(),
                     [&tempoPackage](const auto &problem) { return problem.path == tempoPackage; });
    QVERIFY2(tempoProblem != problems.end(), "the unsupported analyzer package should be reported");
    const auto reason = QString::fromStdString(tempoProblem->reason);
    const auto contract = QString::fromStdString(otter::Api::Tempo::L1::Contract.interfaceId());
    QVERIFY2(reason.contains(contract), qPrintable(reason));
    QVERIFY2(reason.contains(QStringLiteral("supports only F0 and Note")), qPrintable(reason));
    QVERIFY2(reason.contains(QStringLiteral("stays unavailable")), qPrintable(reason));

    // The hosted contract needs no entry, so the two packages yield exactly one problem in total.
    QVERIFY(problems.size() == 1);
}

QTEST_GUILESS_MAIN(UnsupportedContractReportingTest)
