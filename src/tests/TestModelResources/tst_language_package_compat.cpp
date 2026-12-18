// Verify that a voicebank's G2P dependencies resolve against the language closure the runtime
// installs, and that several closure generations can serve different target versions side by side.
// The scenarios also pin the selection rules a resolution must follow: search path order dominates
// version, a dependency target must fall inside [compatVersion, version], and a selection is final
// once made.

#include <cctype>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <stdcorelib/support/versionnumber.h>
#include <synthrt/Core/PackageHandle.h>
#include <synthrt/Core/SynthUnit.h>

#include <lite/Support/StringUtils.h>

#include "SynthrtBootstrap.h"

namespace fs = std::filesystem;
using namespace lite::synthrt;

namespace {

    int failures = 0;

    using Dependencies = std::vector<std::pair<std::string, std::string>>;

    /// The language versions a current voicebank names.
    const Dependencies currentLanguageTargets = {
        {"wolf/lang-cmn", "1.0.0.0"},
        {"wolf/lang-eng", "1.0.0.0"},
        {"wolf/lang-jpn", "1.0.0.0"},
        {"wolf/lang-yue", "1.0.0.0"},
    };

    /// The targets an old closure still satisfies after its versions moved forward.
    const Dependencies oldLanguageTargets = {
        {"wolf/lang-cmn", "1.0.1.0"},
        {"wolf/lang-eng", "1.0.0.0"},
        {"wolf/lang-jpn", "0.0.1.0"},
        {"wolf/lang-yue", "1.0.1.0"},
    };

    /// Record a host-contract assertion without aborting the remaining scenarios.
    void expect(bool condition, const char *what) {
        if (condition) {
            std::cout << "  ok   " << what << "\n";
            return;
        }
        std::cerr << "  FAIL " << what << "\n";
        ++failures;
    }

    bool contains(const std::string &text, const char *part) {
        return text.find(part) != std::string::npos;
    }

    /// Match a phrase without depending on the capitalisation a library version happens to use.
    bool containsIgnoreCase(const std::string &text, const char *part) {
        const auto lower = [](std::string value) {
            for (auto &ch : value) {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return value;
        };
        return lower(text).find(lower(part)) != std::string::npos;
    }

    fs::path nativePath(const QString &path) {
        return StringUtils::qstr_to_path(path);
    }

    stdc::VersionNumber versionNumber(const char *text) {
        const auto parsed = stdc::VersionNumber::fromString(text);
        if (!parsed) {
            std::cerr << "invalid version literal " << text << "\n";
            ++failures;
            return {};
        }
        return *parsed;
    }

    /// Build a manifest that declares no contribution, so loading needs no model or provider.
    std::string descriptorText(const std::string &id, const std::string &version,
                               const std::string &compatVersion,
                               const Dependencies &dependencies) {
        std::string text = R"({"$version": "1.0", "id": ")" + id + R"(", "version": ")" +
                           version + R"(", "compatVersion": ")" + compatVersion +
                           R"(", "runtimeLevel": 1)";
        if (!dependencies.empty()) {
            text += R"(, "dependencies": [)";
            for (std::size_t i = 0; i < dependencies.size(); ++i) {
                if (i != 0) {
                    text += ", ";
                }
                text += R"({"id": ")" + dependencies[i].first + R"(", "version": ")" +
                        dependencies[i].second + R"("})";
            }
            text += "]";
        }
        text += "}";
        return text;
    }

    bool writePackage(const QTemporaryDir &root, const QString &relative, const std::string &id,
                      const std::string &version, const std::string &compatVersion,
                      const Dependencies &dependencies) {
        const QString directory = QDir(root.path()).filePath(relative);
        if (!QDir().mkpath(directory)) {
            std::cerr << "cannot create " << directory.toStdString() << "\n";
            return false;
        }
        QFile file(QDir(directory).filePath(QStringLiteral("desc.json")));
        if (!file.open(QIODevice::WriteOnly)) {
            std::cerr << "cannot open " << file.fileName().toStdString() << "\n";
            return false;
        }
        const QByteArray data =
            QByteArray::fromStdString(descriptorText(id, version, compatVersion, dependencies));
        return file.write(data) == data.size();
    }

    /// Write a closure whose versions all moved past what a current voicebank names.
    bool writeOldClosure(const QTemporaryDir &root) {
        const QString packages = QStringLiteral("old-packages");
        return writePackage(root, packages + QStringLiteral("/wolf-lang-cmn"), "wolf/lang-cmn",
                            "1.0.1.4", "1.0.1.0", {})
               && writePackage(root, packages + QStringLiteral("/wolf-lang-eng"), "wolf/lang-eng",
                               "1.0.0.4", "1.0.0.0", {})
               && writePackage(root, packages + QStringLiteral("/wolf-lang-jpn"), "wolf/lang-jpn",
                               "0.0.1.4", "0.0.1.0", {})
               && writePackage(root, packages + QStringLiteral("/wolf-lang-yue"), "wolf/lang-yue",
                               "1.0.1.4", "1.0.1.0", {});
    }

    /// Bootstrap one unit. A bootstrap failure makes the caller skip the scenario.
    std::unique_ptr<Bootstrap> makeBootstrap(const fs::path &pluginRoot,
                                             const std::vector<fs::path> &packagePaths,
                                             const fs::path &runtimePath) {
        auto created = Bootstrap::create(pluginRoot, packagePaths, runtimePath, Backend::Cpu, -1);
        if (!created) {
            std::cerr << "the unit does not bootstrap: " << created.error().toString() << "\n";
            return nullptr;
        }
        return created.take();
    }

    // A. A current voicebank resolves against the language packages the runtime installs.
    int bundledClosureResolvesVoicebank(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== bundled language closure ==\n";
        const fs::path languagePackages = pluginRoot / "wolf" / "packages";
        if (!fs::is_directory(languagePackages)) {
            std::cerr << "no bundled language packages at " << languagePackages << "; skipping\n";
            return 77;
        }

        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        if (!writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                          "test/compat-voicebank", "1.0.0.0", "1.0.0.0",
                          currentLanguageTargets)) {
            std::cerr << "cannot prepare the test voicebank\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));

        auto bootstrap = makeBootstrap(pluginRoot, {languagePackages, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto opened =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank", srt::SynthUnit::Load);
        expect(static_cast<bool>(opened),
               "a voicebank naming the bundled language packages loads");
        if (!opened) {
            std::cerr << "  reason: " << opened.error().toString() << "\n";
            return 1;
        }
        const auto handle = opened.take();
        expect(handle.isLoaded(), "the voicebank package is committed");
        return failures == before ? 0 : 1;
    }

    // B. A closure whose compatibility floor moved past the named versions refuses the voicebank.
    int oldClosureRejectsCurrentVoicebank(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== an old language closure rejects a current voicebank ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        if (!writeOldClosure(root)
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                             "test/compat-voicebank", "1.0.0.0", "1.0.0.0",
                             currentLanguageTargets)) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path oldPackages =
            nativePath(QDir(root.path()).filePath(QStringLiteral("old-packages")));

        auto bootstrap = makeBootstrap(pluginRoot, {oldPackages, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto opened =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank", srt::SynthUnit::Load);
        expect(!opened, "a voicebank naming versions the closure no longer provides is refused");
        if (opened) {
            std::cerr << "  the voicebank loaded although its dependencies are not installed\n";
            return 1;
        }
        const auto reason = opened.error().toString();
        std::cerr << "  reason: " << reason << "\n";
        expect(containsIgnoreCase(reason, "no installed package satisfies dependency"),
               "the refusal names the unsatisfied dependency");
        expect(contains(reason, "wolf/lang-cmn"), "the refusal names wolf/lang-cmn");
        expect(contains(reason, "wolf/lang-cmn 1.0"),
               "the refusal names the version the voicebank requests");
        // VersionNumber drops trailing zero components, so accept both spellings of the range.
        expect(contains(reason, "[1.0.1, 1.0.1.4]") || contains(reason, "[1.0.1.0, 1.0.1.4]"),
               "the refusal lists the installed compatibility range");
        return failures == before ? 0 : 1;
    }

    // C. The same old closure still serves a voicebank that names the versions it provides.
    int oldClosureAcceptsOldTarget(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== an old language closure serves an old voicebank ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        if (!writeOldClosure(root)
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                             "test/old-voicebank", "1.0.0.0", "1.0.0.0", oldLanguageTargets)) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path oldPackages =
            nativePath(QDir(root.path()).filePath(QStringLiteral("old-packages")));

        auto bootstrap = makeBootstrap(pluginRoot, {oldPackages, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto opened =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank", srt::SynthUnit::Load);
        expect(static_cast<bool>(opened),
               "a voicebank naming the versions the closure provides loads");
        if (!opened) {
            std::cerr << "  reason: " << opened.error().toString() << "\n";
            return 1;
        }
        const auto handle = opened.take();
        expect(handle.isLoaded(), "the voicebank package is committed");
        return failures == before ? 0 : 1;
    }

    // D. Two installed versions of one identifier serve two voicebanks that name different targets.
    int dualClosureResolvesPerTarget(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== two closures in one search root ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        const QString packages = QStringLiteral("dual-packages");
        if (!writePackage(root, packages + QStringLiteral("/test-g2p-1"), "wolf/test-g2p",
                          "1.0.0.0", "1.0.0.0", {})
            || !writePackage(root, packages + QStringLiteral("/test-g2p-2"), "wolf/test-g2p",
                             "2.0.0.0", "2.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-1"),
                             "test/dual-voicebank-1", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-2"),
                             "test/dual-voicebank-2", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "2.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path dualPackages =
            nativePath(QDir(root.path()).filePath(QStringLiteral("dual-packages")));

        auto bootstrap = makeBootstrap(pluginRoot, {dualPackages, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto first =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank-1",
                                          srt::SynthUnit::Load);
        expect(static_cast<bool>(first), "a voicebank naming test-g2p 1.0.0.0 loads");
        if (!first) {
            std::cerr << "  reason: " << first.error().toString() << "\n";
            return 1;
        }
        const auto firstHandle = first.take();
        expect(firstHandle.isLoaded(), "the 1.0.0.0 voicebank is committed");
        auto second =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank-2",
                                          srt::SynthUnit::Load);
        expect(static_cast<bool>(second), "a voicebank naming test-g2p 2.0.0.0 loads");
        if (!second) {
            std::cerr << "  reason: " << second.error().toString() << "\n";
            return 1;
        }
        const auto secondHandle = second.take();
        expect(secondHandle.isLoaded(), "the 2.0.0.0 voicebank is committed");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("1.0.0.0"))
                   .has_value(),
               "the 1.0.0.0 package stays loaded");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("2.0.0.0"))
                   .has_value(),
               "the 2.0.0.0 package stays loaded");
        return failures == before ? 0 : 1;
    }

    // E. One search path holding the same identity twice is refused rather than silently resolved.
    int duplicateIdentityRejected(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== a duplicated package identity ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        const QString packages = QStringLiteral("dup-packages");
        if (!writePackage(root, packages + QStringLiteral("/first"), "wolf/test-g2p", "1.0.0.0",
                          "1.0.0.0", {})
            || !writePackage(root, packages + QStringLiteral("/second"), "wolf/test-g2p",
                             "1.0.0.0", "1.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                             "test/dup-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path dupPackages =
            nativePath(QDir(root.path()).filePath(QStringLiteral("dup-packages")));

        auto bootstrap = makeBootstrap(pluginRoot, {dupPackages, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto opened =
            bootstrap->unit().openPackage(voicebankParent / "test-voicebank", srt::SynthUnit::Load);
        expect(!opened, "a search path holding one identity twice is refused");
        if (opened) {
            std::cerr << "  the voicebank loaded although the identity is duplicated\n";
            return 1;
        }
        const auto reason = opened.error().toString();
        std::cerr << "  reason: " << reason << "\n";
        expect(contains(reason, "duplicate identity"), "the refusal names the duplicate identity");
        return failures == before ? 0 : 1;
    }

    // F. Two search paths serve different versions of one identifier in one process.
    int crossPathClosuresCoexist(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== two search paths serving different versions ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        // Neither path holds both versions, so a voicebank can only resolve against the path that
        // carries its target.
        const QString installed = QStringLiteral("installed-packages");
        const QString deployed = QStringLiteral("deployed-packages");
        if (!writePackage(root, installed + QStringLiteral("/test-g2p-2"), "wolf/test-g2p",
                          "2.0.0.0", "2.0.0.0", {})
            || !writePackage(root, deployed + QStringLiteral("/test-g2p-1"), "wolf/test-g2p",
                             "1.0.0.0", "1.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-new"),
                             "test/new-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "2.0.0.0"}})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-old"),
                             "test/cross-old-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path installedPath = nativePath(QDir(root.path()).filePath(installed));
        const fs::path deployedPath = nativePath(QDir(root.path()).filePath(deployed));

        auto bootstrap =
            makeBootstrap(pluginRoot, {installedPath, deployedPath, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto newer = bootstrap->unit().openPackage(voicebankParent / "test-voicebank-new",
                                                   srt::SynthUnit::Load);
        expect(static_cast<bool>(newer),
               "a voicebank naming test-g2p 2.0.0.0 resolves from the first search path");
        if (!newer) {
            std::cerr << "  reason: " << newer.error().toString() << "\n";
            return 1;
        }
        const auto newerHandle = newer.take();
        expect(newerHandle.isLoaded(), "the 2.0.0.0 voicebank is committed");

        auto older = bootstrap->unit().openPackage(voicebankParent / "test-voicebank-old",
                                                   srt::SynthUnit::Load);
        expect(static_cast<bool>(older),
               "a voicebank naming test-g2p 1.0.0.0 resolves from the second search path");
        if (!older) {
            std::cerr << "  reason: " << older.error().toString() << "\n";
            return 1;
        }
        const auto olderHandle = older.take();
        expect(olderHandle.isLoaded(), "the 1.0.0.0 voicebank is committed");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("2.0.0.0"))
                   .has_value(),
               "the first path's version stays loaded");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("1.0.0.0"))
                   .has_value(),
               "the second path's version loads alongside it");
        return failures == before ? 0 : 1;
    }

    // G. Search path order dominates version: only the first path holding a candidate competes.
    int searchPathOrderDominatesVersion(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== search path order dominates version ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        // Both Packages satisfy an edge naming 1.0.0.0, and the first path holds the lower version.
        // Selecting 2.0.0.0 would mean the search climbed past a path that already had a candidate.
        const QString install = QStringLiteral("install-packages");
        const QString deploy = QStringLiteral("deploy-packages");
        if (!writePackage(root, install + QStringLiteral("/test-g2p"), "wolf/test-g2p", "1.5.0.0",
                          "1.0.0.0", {})
            || !writePackage(root, deploy + QStringLiteral("/test-g2p"), "wolf/test-g2p", "2.0.0.0",
                             "1.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-low"),
                             "test/low-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank-high"),
                             "test/high-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "2.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path installPath = nativePath(QDir(root.path()).filePath(install));
        const fs::path deployPath = nativePath(QDir(root.path()).filePath(deploy));

        auto bootstrap =
            makeBootstrap(pluginRoot, {installPath, deployPath, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto low = bootstrap->unit().openPackage(voicebankParent / "test-voicebank-low",
                                                 srt::SynthUnit::Load);
        expect(static_cast<bool>(low), "a voicebank naming test-g2p 1.0.0.0 loads");
        if (!low) {
            std::cerr << "  reason: " << low.error().toString() << "\n";
            return 1;
        }
        const auto lowHandle = low.take();
        expect(lowHandle.isLoaded(), "the 1.0.0.0 voicebank is committed");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("1.5.0.0"))
                   .has_value(),
               "the first search path's 1.5.0.0 is selected");
        expect(!bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("2.0.0.0"))
                    .has_value(),
               "the later search path's higher 2.0.0.0 is not selected");

        auto high = bootstrap->unit().openPackage(voicebankParent / "test-voicebank-high",
                                                  srt::SynthUnit::Load);
        expect(static_cast<bool>(high),
               "a voicebank naming test-g2p 2.0.0.0 loads from the later path");
        if (!high) {
            std::cerr << "  reason: " << high.error().toString() << "\n";
            return 1;
        }
        const auto highHandle = high.take();
        expect(highHandle.isLoaded(), "the 2.0.0.0 voicebank is committed");
        expect(bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("2.0.0.0"))
                   .has_value(),
               "the later search path serves a target the first path has no candidate for");
        return failures == before ? 0 : 1;
    }

    // H. An edge accepts the closed interval [compatVersion, version] and nothing outside it.
    int compatibilityIntervalBounds(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== the compatibility interval of an installed Package ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        const QString packages = QStringLiteral("bounds-packages");
        if (!writePackage(root, packages + QStringLiteral("/test-g2p"), "wolf/test-g2p", "2.0.0.0",
                          "1.0.0.0", {})) {
            std::cerr << "cannot prepare the test package\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path boundsPackages = nativePath(QDir(root.path()).filePath(packages));

        struct BoundCase {
            const char *voicebank;
            const char *target;
            bool accepted;
        };
        const BoundCase bounds[] = {
            {"test-voicebank-floor", "1.0.0.0", true},
            {"test-voicebank-ceiling", "2.0.0.0", true},
            {"test-voicebank-below", "0.9.9.9", false},
            {"test-voicebank-above", "2.0.0.1", false},
        };
        for (const auto &bound : bounds) {
            if (!writePackage(root,
                              QStringLiteral("voicebanks/") + QString::fromUtf8(bound.voicebank),
                              std::string("test/") + bound.voicebank, "1.0.0.0", "1.0.0.0",
                              {{"wolf/test-g2p", bound.target}})) {
                std::cerr << "cannot prepare " << bound.voicebank << "\n";
                return 1;
            }
            // Each case gets its own unit, because a refused load must not leave state behind that
            // decides the next case.
            auto bootstrap =
                makeBootstrap(pluginRoot, {boundsPackages, voicebankParent}, runtimePath);
            if (!bootstrap) {
                return 77;
            }
            auto opened = bootstrap->unit().openPackage(voicebankParent / bound.voicebank,
                                                        srt::SynthUnit::Load);
            const std::string verdict = std::string(bound.voicebank) + " naming " + bound.target +
                                        (bound.accepted ? " loads" : " is refused");
            expect(static_cast<bool>(opened) == bound.accepted, verdict.c_str());
            if (opened) {
                const auto handle = opened.take();
                const std::string committed = std::string(bound.voicebank) + " is committed";
                expect(handle.isLoaded(), committed.c_str());
                continue;
            }
            const auto reason = opened.error().toString();
            std::cerr << "  reason: " << reason << "\n";
            const std::string named = std::string("the refusal of ") + bound.voicebank +
                                      " names the unsatisfied dependency";
            expect(contains(reason, "no installed package satisfies dependency wolf/test-g2p"),
                   named.c_str());
            const std::string interval = std::string("the refusal of ") + bound.voicebank +
                                         " lists the compatibility interval";
            // VersionNumber drops trailing zero components, so accept both spellings of the range.
            expect(contains(reason, "[1.0, 2.0]") || contains(reason, "[1.0.0.0, 2.0.0.0]"),
                   interval.c_str());
        }
        return failures == before ? 0 : 1;
    }

    // J. A newer copy that declares an older floor replaces the g2p an existing voicebank resolves
    // to, while a copy that pins its floor to itself leaves the old voicebank on the old one. This
    // decides whether installing a language package can change an existing document's phonemes,
    // and it is why an absent compatVersion matters: it pins the copy to its own version.
    int newerCopyTakesOverThroughItsFloor(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== a newer copy replaces the resolved g2p through its floor ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        const QString packages = QStringLiteral("floor-packages");
        if (!writePackage(root, packages + QStringLiteral("/test-g2p-1"), "wolf/test-g2p",
                          "1.0.0.0", "1.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                             "test/floor-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path floorPackages = nativePath(QDir(root.path()).filePath(packages));
        const fs::path newerDirectory = floorPackages / "test-g2p-2";
        const QString newerDirectoryPath = StringUtils::path_to_qstr(newerDirectory);

        // Rewrite the newer copy with the floor under test. Removing the directory first keeps a
        // stale descriptor from deciding the case.
        const auto rewriteNewer = [&](const std::string &compat,
                                      const bool omitCompat) {
            std::error_code error;
            fs::remove_all(newerDirectory, error);
            if (!QDir().mkpath(newerDirectoryPath))
                return false;
            QFile file(QDir(newerDirectoryPath).filePath(QStringLiteral("desc.json")));
            if (!file.open(QIODevice::WriteOnly))
                return false;
            std::string text = R"({"$version": "1.0", "id": "wolf/test-g2p", "version": "2.0.0.0")";
            if (!omitCompat)
                text += R"(, "compatVersion": ")" + compat + "\"";
            text += R"(, "runtimeLevel": 1})";
            const QByteArray data = QByteArray::fromStdString(text);
            return file.write(data) == data.size();
        };

        // A fresh unit per case, so one case cannot decide the next one. The committed closure is
        // owned by the handle openPackage() returned: dropping the last handle releases it, and
        // findLoadedPackage() then reports nothing, so the unit and the handle have to outlive the
        // checks together. It returns them when the voicebank loaded, and asserts the load verdict
        // the caller expects.
        struct Opened {
            std::unique_ptr<Bootstrap> bootstrap;
            srt::PackageHandle voicebank;
        };
        const auto openVoicebank = [&](const bool expectLoaded, const char *what,
                                       std::string *refusal = nullptr) -> std::optional<Opened> {
            auto bootstrap =
                makeBootstrap(pluginRoot, {floorPackages, voicebankParent}, runtimePath);
            if (!bootstrap)
                return std::nullopt;
            auto opened = bootstrap->unit().openPackage(voicebankParent / "test-voicebank",
                                                        srt::SynthUnit::Load);
            expect(static_cast<bool>(opened) == expectLoaded, what);
            if (!opened) {
                const auto reason = opened.error().toString();
                std::cerr << "  reason: " << reason << "\n";
                if (refusal)
                    *refusal = reason;
                return std::nullopt;
            }
            return Opened{std::move(bootstrap), opened.take()};
        };
        const auto commits = [](Bootstrap &bootstrap, const char *version) {
            return bootstrap.unit()
                .findLoadedPackage("wolf/test-g2p", versionNumber(version))
                .has_value();
        };

        // The floor reaches the target the voicebank names, so the higher copy is selected.
        if (!rewriteNewer("1.0.0.0", false)) {
            std::cerr << "cannot prepare the newer copy\n";
            return 1;
        }
        if (auto opened = openVoicebank(true, "a voicebank loads while a newer copy serves its "
                                               "target")) {
            expect(commits(*opened->bootstrap, "2.0.0.0"),
                   "the newer copy is the one committed for the older target");
            expect(!commits(*opened->bootstrap, "1.0.0.0"),
                   "the older copy is not committed alongside it");
        }

        // Pinning the floor to its own version keeps the newer copy out of the way.
        if (!rewriteNewer("2.0.0.0", false)) {
            std::cerr << "cannot repin the newer copy\n";
            return 1;
        }
        if (auto opened = openVoicebank(true, "a voicebank loads while the newer copy pins its "
                                               "floor")) {
            expect(commits(*opened->bootstrap, "1.0.0.0"),
                   "the older copy keeps the target when the newer one pins its floor");
            expect(!commits(*opened->bootstrap, "2.0.0.0"),
                   "the newer copy stays out of the closure");
        }

        // An absent compatVersion pins the copy to its own version, so it cannot serve the target.
        // The older copy is removed first: this case is about a copy that cannot serve the target,
        // not about a dependency nothing can satisfy, and a copy that stays installed would answer
        // the dependency on its own.
        std::error_code removed;
        fs::remove_all(floorPackages / "test-g2p-1", removed);
        if (removed) {
            std::cerr << "cannot isolate the newer copy: " << removed.message() << "\n";
            return 1;
        }
        if (!rewriteNewer({}, true)) {
            std::cerr << "cannot write the newer copy without a floor\n";
            return 1;
        }
        std::string refusal;
        openVoicebank(false, "a copy without a compatVersion cannot serve an older target",
                      &refusal);
        expect(contains(refusal, "[2.0, 2.0]") || contains(refusal, "[2.0.0.0, 2.0.0.0]"),
               "the refusal pins the copy to its own version");
        return failures == before ? 0 : 1;
    }

    // I. A selected candidate that fails later fails the load instead of falling back.
    int selectionFailureDoesNotFallBack(const fs::path &pluginRoot, const fs::path &runtimePath) {
        const int before = failures;
        std::cout << "\n== a selected Package that cannot resolve its own dependency ==\n";
        QTemporaryDir root;
        if (!root.isValid()) {
            std::cerr << "cannot create a temporary directory\n";
            return 1;
        }
        // The first path holds the higher version, which names a dependency nothing provides. The
        // second path holds a lower version that would resolve. Retrying it would hide a broken
        // installation and break the promise that a selection is final.
        const QString install = QStringLiteral("install-packages");
        const QString deploy = QStringLiteral("deploy-packages");
        if (!writePackage(root, install + QStringLiteral("/test-g2p"), "wolf/test-g2p", "1.5.0.0",
                          "1.0.0.0", {{"wolf/absent-lib", "1.0.0.0"}})
            || !writePackage(root, deploy + QStringLiteral("/test-g2p"), "wolf/test-g2p", "1.0.0.0",
                             "1.0.0.0", {})
            || !writePackage(root, deploy + QStringLiteral("/deploy-only"), "wolf/deploy-only",
                             "1.0.0.0", "1.0.0.0", {})
            || !writePackage(root, QStringLiteral("voicebanks/test-voicebank"),
                             "test/fallback-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/test-g2p", "1.0.0.0"}})
            || !writePackage(root, QStringLiteral("voicebanks/control-voicebank"),
                             "test/control-voicebank", "1.0.0.0", "1.0.0.0",
                             {{"wolf/deploy-only", "1.0.0.0"}})) {
            std::cerr << "cannot prepare the test packages\n";
            return 1;
        }
        const fs::path voicebankParent =
            nativePath(QDir(root.path()).filePath(QStringLiteral("voicebanks")));
        const fs::path installPath = nativePath(QDir(root.path()).filePath(install));
        const fs::path deployPath = nativePath(QDir(root.path()).filePath(deploy));

        auto bootstrap =
            makeBootstrap(pluginRoot, {installPath, deployPath, voicebankParent}, runtimePath);
        if (!bootstrap) {
            return 77;
        }
        auto opened = bootstrap->unit().openPackage(voicebankParent / "test-voicebank",
                                                    srt::SynthUnit::Load);
        expect(!opened,
               "a voicebank whose selected Package cannot resolve its dependency is refused");
        if (opened) {
            std::cerr << "  the voicebank loaded although the selected Package failed\n";
            return 1;
        }
        const auto reason = opened.error().toString();
        std::cerr << "  reason: " << reason << "\n";
        expect(contains(reason, "wolf/absent-lib"),
               "the refusal names the missing dependency of the selected Package");
        expect(contains(reason, "failed to resolve dependency of wolf/test-g2p"),
               "the refusal names the selected Package");
        expect(!bootstrap->unit().findLoadedPackage("wolf/test-g2p", versionNumber("1.0.0.0"))
                    .has_value(),
               "the other search path's lower version is not selected instead");

        // The control proves the second path was searchable, so the assertion above cannot pass
        // merely because that path was never enumerated.
        auto control = bootstrap->unit().openPackage(voicebankParent / "control-voicebank",
                                                     srt::SynthUnit::Load);
        expect(static_cast<bool>(control),
               "the second search path still serves its own Packages after the failure");
        if (control) {
            const auto controlHandle = control.take();
            expect(controlHandle.isLoaded(), "the control voicebank is committed");
        }
        return failures == before ? 0 : 1;
    }

}

int runLanguagePackageCompat() {
    failures = 0;
    const fs::path pluginRoot(TEST_PLUGIN_ROOT);
    const fs::path runtimePath(TEST_ONNXRUNTIME_DIR);
    if (!fs::is_directory(pluginRoot)) {
        std::cerr << "no plugin root at " << pluginRoot << "; skipping\n";
        return 77;
    }
    if (!fs::is_directory(runtimePath)) {
        std::cerr << "no ONNX runtime at " << runtimePath << "; skipping\n";
        return 77;
    }

    bool skipped = false;
    bool failed = false;
    using Scenario = int (*)(const fs::path &, const fs::path &);
    const Scenario scenarios[] = {bundledClosureResolvesVoicebank,
                                  oldClosureRejectsCurrentVoicebank, oldClosureAcceptsOldTarget,
                                  dualClosureResolvesPerTarget, duplicateIdentityRejected,
                                  crossPathClosuresCoexist, searchPathOrderDominatesVersion,
                                  compatibilityIntervalBounds, selectionFailureDoesNotFallBack,
                                  newerCopyTakesOverThroughItsFloor};
    for (const Scenario scenario : scenarios) {
        const int result = scenario(pluginRoot, runtimePath);
        if (result == 77) {
            skipped = true;
        } else if (result != 0) {
            failed = true;
        }
    }
    if (failed || failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return skipped ? 77 : 0;
}
