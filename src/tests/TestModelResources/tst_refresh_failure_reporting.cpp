// A refresh must distinguish a scan whose packages all failed to open from one that found no
// packages at all, because a caller that reads only the result otherwise cannot tell them apart.
// An empty or missing root is a valid empty install and stays a success.

#include "SynthrtEngine.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <QScopeGuard>
#include <QTemporaryDir>

#include <lite/Core/SingletonRegistry.h>

namespace fs = std::filesystem;

namespace {

    int failures = 0;

    void expect(bool condition, const std::string &what) {
        if (condition) {
            std::cout << "  ok   " << what << "\n";
            return;
        }
        std::cerr << "  FAIL " << what << "\n";
        ++failures;
    }

    /// A manifest that declares no contribution, so opening needs no model or provider and the
    /// package publishes no singer. What a refresh published is read from its opened-package list.
    void writePackage(const fs::path &directory, const std::string &id,
                      const std::string &version) {
        std::error_code error;
        fs::create_directories(directory, error);
        std::ofstream out(directory / "desc.json", std::ios::binary);
        out << R"({"$version": "1.0", "id": ")" << id << R"(", "version": ")" << version
            << R"(", "compatVersion": ")" << version << R"(", "runtimeLevel": 1})";
    }

    /// A declaration that cannot be read, so the package is discovered and then fails to open.
    void writeBrokenPackage(const fs::path &directory) {
        std::error_code error;
        fs::create_directories(directory, error);
        std::ofstream out(directory / "desc.json", std::ios::binary);
        out << "not a manifest";
    }

    bool namesPath(const std::vector<lite::synthrt::PackageProblem> &problems,
                   const fs::path &path) {
        return std::any_of(problems.begin(), problems.end(),
                           [&path](const auto &problem) { return problem.path == path; });
    }

    std::string problemPaths(const std::vector<lite::synthrt::PackageProblem> &problems) {
        std::string joined;
        for (const auto &problem : problems) {
            joined += joined.empty() ? problem.path.string() : ", " + problem.path.string();
        }
        return joined.empty() ? "(none)" : joined;
    }

    bool ignoreCaseContains(const std::string &text, const char *part) {
        const auto lower = [](std::string value) {
            for (auto &ch : value)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return value;
        };
        return lower(text).find(lower(part)) != std::string::npos;
    }

    struct RefreshOutcome {
        bool succeeded = false;
        std::size_t entries = 0;
        std::size_t packages = 0;
        std::string error;
        std::vector<lite::synthrt::PackageProblem> problems;

        /// The combination a caller cannot tell apart from "there is nothing installed here".
        bool silent() const {
            return succeeded && entries == 0 && packages == 0 && problems.empty();
        }
    };

    RefreshOutcome refresh(SynthrtEngine &engine, const std::vector<fs::path> &roots) {
        RefreshOutcome outcome;
        std::vector<lite::synthrt::PackageEntry> packages;
        auto refreshed = engine.refreshVoicebanks(roots, &outcome.problems,
                                                  SynthrtEngine::RescanMode::Reload, &packages);
        outcome.succeeded = static_cast<bool>(refreshed);
        if (refreshed) {
            outcome.entries = refreshed->size();
        } else {
            outcome.error = refreshed.error().toString();
        }
        outcome.packages = packages.size();
        std::cout << "  outcome: " << (outcome.succeeded ? "success" : "failure")
                  << ", entries=" << outcome.entries << ", packages=" << outcome.packages
                  << ", problems=" << outcome.problems.size() << " ["
                  << problemPaths(outcome.problems) << "]\n";
        if (!outcome.error.empty())
            std::cout << "  reason: " << outcome.error << "\n";
        return outcome;
    }

    // A. One search root holding the same identity twice.
    void duplicateIdentityFailsTheRefresh(SynthrtEngine &engine, const fs::path &root) {
        std::cout << "\n== duplicate identity in one search root ==\n";
        writePackage(root / "first", "test/rescan-duplicate", "1.0.0.0");

        // The healthy root proves the fixture opens, so a later failure cannot be blamed on it.
        const auto healthy = refresh(engine, {root});
        expect(healthy.succeeded && healthy.packages == 1 && healthy.problems.empty(),
               "a search root with one package refreshes and publishes it");

        // The second copy carries the identity that already occupies the root. Opening either copy
        // builds the dependency catalog over the root, so the loader refuses both instead of
        // choosing one of them.
        writePackage(root / "second", "test/rescan-duplicate", "1.0.0.0");
        const auto duplicated = refresh(engine, {root});
        expect(!duplicated.succeeded, "a root whose packages cannot be opened fails the refresh");
        expect(!duplicated.silent(),
               "a root whose packages cannot be opened does not refresh as a clean empty success");
        expect(duplicated.packages == 0, "a failed refresh publishes no package");
        expect(ignoreCaseContains(duplicated.error, "2 packages failed to load"),
               "the failure counts the packages it could not load");
        expect(namesPath(duplicated.problems, root / "first") &&
                   namesPath(duplicated.problems, root / "second"),
               "the failure reports both duplicate directories as problems");
    }

    // B. One bad package beside a good one still publishes the good one.
    void partialFailurePublishesProblems(SynthrtEngine &engine, const fs::path &root) {
        std::cout << "\n== one unreadable package beside a good one ==\n";
        writePackage(root / "good", "test/rescan-good", "1.0.0.0");
        writeBrokenPackage(root / "broken");

        const auto mixed = refresh(engine, {root});
        expect(mixed.succeeded, "a root that still holds a readable package refreshes");
        expect(mixed.packages == 1, "the readable package stays published");
        expect(namesPath(mixed.problems, root / "broken"),
               "the unreadable package is reported as a problem");
        expect(!namesPath(mixed.problems, root / "good"),
               "the readable package is not reported as a problem");
    }

    // C. An install that holds no package is a valid empty catalog, not a failed scan.
    void emptyAndMissingRootsRefreshEmpty(SynthrtEngine &engine, const fs::path &root,
                                          const fs::path &neverDeployed) {
        std::cout << "\n== roots without any package ==\n";
        std::error_code created;
        fs::create_directories(root, created);

        const auto empty = refresh(engine, {root});
        expect(empty.succeeded, "a root without packages refreshes successfully");
        expect(empty.entries == 0 && empty.packages == 0 && empty.problems.empty(),
               "a root without packages publishes an empty catalog without problems");

        // A root that was never created reads the same way. Reporting it is the job of the layer
        // that validates configured roots before the scan, not of the package scanner: an empty
        // root and a missing root both mean "nothing is installed here".
        const auto missing = refresh(engine, {neverDeployed});
        expect(missing.succeeded, "a root that does not exist refreshes successfully");
        expect(missing.entries == 0 && missing.packages == 0 && missing.problems.empty(),
               "a root that does not exist publishes the same empty catalog");
    }

}

int runRefreshFailureReporting() {
    failures = 0;
    const fs::path pluginRoot = SynthrtEngine::defaultPluginRoot();
    const fs::path runtimePath = SynthrtEngine::defaultRuntimePath();
    if (!fs::is_directory(pluginRoot) || !fs::is_directory(runtimePath)) {
        std::cerr << "no deployed plugin tree at " << pluginRoot << " or runtime at " << runtimePath
                  << ": build the DsEditorLite target first; skipping\n";
        return 77;
    }

    QTemporaryDir temporary;
    if (!temporary.isValid()) {
        std::cerr << "cannot create a temporary directory\n";
        return 1;
    }
    const fs::path fixture(temporary.path().toStdWString());
    const fs::path duplicateRoot = fixture / "duplicate-root";
    const fs::path mixedRoot = fixture / "mixed-root";
    const fs::path emptyRoot = fixture / "empty-root";
    const fs::path neverDeployed = fixture / "never-deployed";
    // Deploy one healthy package per initialized root first, so initialization itself scans
    // something valid.
    writePackage(duplicateRoot / "first", "test/rescan-duplicate", "1.0.0.0");
    writePackage(mixedRoot / "good", "test/rescan-good", "1.0.0.0");
    std::error_code created;
    fs::create_directories(emptyRoot, created);

    auto *engine = SingletonRegistry::create<SynthrtEngine>(nullptr);
    const auto engineCleanup = qScopeGuard([&] { SingletonRegistry::destroy(engine); });
    expect(engine != nullptr, "the engine is registered");
    if (engine == nullptr) {
        return 1;
    }
    const auto roots = QStringList{QString::fromStdWString(duplicateRoot.wstring()),
                                   QString::fromStdWString(mixedRoot.wstring()),
                                   QString::fromStdWString(emptyRoot.wstring())};
    expect(engine->initialize(roots, {}, QStringLiteral("CPU"), -1, pluginRoot, runtimePath),
           "the engine initializes over the fixture search roots");
    if (!engine->initialized()) {
        return 1;
    }

    duplicateIdentityFailsTheRefresh(*engine, duplicateRoot);
    partialFailurePublishesProblems(*engine, mixedRoot);
    emptyAndMissingRootsRefreshEmpty(*engine, emptyRoot, neverDeployed);
    if (failures == 0) {
        fs::remove_all(fixture);
    } else {
        std::cerr << "fixtures left in " << fixture << "\n";
    }
    std::cout << (failures == 0 ? "ok\n" : "failures\n");
    return failures == 0 ? 0 : 1;
}
