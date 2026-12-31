#include "tst_automation_protocol.h"
#include "Automation/Public/AdmissionController.h"
#include "Automation/Public/AutomationAccessPolicy.h"
#include "Automation/Public/AutomationFileGuard.h"
#include "Automation/Public/PublicAutomationRegistry.h"
#include "Automation/Mcp/McpRequestDispatcher.h"
#include "Automation/Native/NativeJsonRpcDispatcher.h"
#include "Automation/OperationIds.h"
#include "TestRuntime.h"
#include "Utils/UiLanguageManager.h"

#include <lite/AutomationWire/JsonSchema.h>
#include <lite/AutomationWire/PublicConstants.h>
#include <lite/AutomationWire/PublicToolContract.h>
#include <lite/ProjectModel/AppModel/Clip.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Note.h>

#include <QCoreApplication>
#include <QtTest>
#include "../TestSupport/TestAssertions.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSemaphore>
#include <QScopeGuard>
#include <QSet>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QVersionNumber>

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <utility>

namespace {
    using TestSupport::expect;

    struct PackageRefreshTestControl {
        QString privatePath;
        int starts = 0;
        bool deferNext = false;
        bool failNext = false;
        Automation::PackageRefreshCommitGate pendingCommitGate;
        Automation::PackageRefreshCompletion pendingCompletion;
    };

    struct MidiExportTestControl {
        QSemaphore entered;
        QSemaphore release;
    };

    struct ProjectInputTestControl {
        Automation::PublicProjectInputRevalidator revalidateOpen;
        Automation::InvocationSource invocationSource = Automation::InvocationSource::PublicMcp;
    };

    struct AudioPathUpdateTestControl {
        QList<Automation::PublicAudioPathUpdateRequest> requests;
    };

    QJsonObject nativeRequest(const QJsonValue &id, const QString &method,
                              const std::optional<QJsonValue> &params = std::nullopt) {
        QJsonObject request{
            {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
            {QStringLiteral("id"),      id                   },
            {QStringLiteral("method"),  method               },
        };
        if (params)
            request.insert(QStringLiteral("params"), *params);
        return request;
    }

    int nativeErrorCode(const QJsonObject &response) {
        return response.value(QStringLiteral("error"))
            .toObject()
            .value(QStringLiteral("code"))
            .toInt();
    }

    QJsonObject nativeErrorData(const QJsonObject &response) {
        return response.value(QStringLiteral("error"))
            .toObject()
            .value(QStringLiteral("data"))
            .toObject();
    }

    void reportFailure(const QString &operationId,
                       const Automation::AutomationResult<QJsonObject> &result) {
        if (result)
            return;
        const auto &failure = result.getError();
        QTextStream(stderr) << "DETAIL " << operationId << ": "
                            << Automation::errorCodeName(failure.code) << ", " << failure.fieldPath
                            << ", " << failure.message << Qt::endl;
    }

    template <typename Predicate>
    bool waitUntil(Predicate &&predicate, const int timeoutMs = 2000) {
        QElapsedTimer timer;
        timer.start();
        while (!predicate()) {
            if (timer.hasExpired(timeoutMs))
                return false;
            QThread::msleep(1);
        }
        return true;
    }

    Automation::PublicAutomationHostServices
        hostServices(Automation::CoreRuntime &runtime,
                     ProjectInputTestControl *projectInputControl = nullptr,
                     AudioPathUpdateTestControl *audioPathUpdateControl = nullptr) {
        Automation::PublicAutomationHostServices services;
        const auto secondDocument = Automation::DocumentId::create();
        services.documentStatus = [&runtime, secondDocument] {
            const auto document = runtime.documentVersion();
            const QJsonObject entry{
                {QStringLiteral("document_id"), document.documentId.toString()        },
                {QStringLiteral("revision"),    static_cast<qint64>(document.revision)},
                {QStringLiteral("active"),      true                                  },
            };
            return QJsonArray{
                entry, QJsonObject{{"document_id", secondDocument.toString()},
                                   {"revision", 0},
                                   {"active", false}}
            };
        };
        services.windowStatus = [&runtime, secondDocument] {
            const QJsonObject entry{
                {QStringLiteral("window_id"),   QStringLiteral("registry-window")              },
                {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()},
                {QStringLiteral("active"),      true                                           },
            };
            return QJsonArray{
                entry, QJsonObject{{"window_id", "second-window"},
                                   {"document_id", secondDocument.toString()},
                                   {"active", false}}
            };
        };
        if (projectInputControl) {
            services.openDocument =
                [projectInputControl](const Automation::PublicDocumentOpenRequest &request)
                -> Automation::AutomationResult<Automation::TaskAcceptedResult> {
                projectInputControl->revalidateOpen = request.revalidatePlan;
                projectInputControl->invocationSource = request.command.source;
                return Automation::AutomationError::invalidArgument(
                    QStringLiteral("test"), QStringLiteral("Test host captured the open request"));
            };
        }
        if (audioPathUpdateControl) {
            services.updateAudioClipPath =
                [audioPathUpdateControl](const Automation::PublicAudioPathUpdateRequest &request)
                -> Automation::AutomationResult<Automation::TaskAcceptedResult> {
                audioPathUpdateControl->requests.append(request);
                return Automation::TaskAcceptedResult{Automation::TaskId::create(),
                                                      request.command.expected, false};
            };
        }
        return services;
    }

    QJsonObject commandArguments(const Automation::DocumentVersion &document) {
        return {
            {QStringLiteral("document_id"),   document.documentId.toString()        },
            {QStringLiteral("base_revision"), static_cast<qint64>(document.revision)},
        };
    }

    QJsonObject mergeCommandArguments(const Automation::DocumentVersion &document,
                                      const QJsonObject &operationArguments) {
        auto result = commandArguments(document);
        for (auto it = operationArguments.constBegin(); it != operationArguments.constEnd(); ++it)
            result.insert(it.key(), it.value());
        return result;
    }

    QList<int> createdObjectIds(const QJsonObject &mutation, const QString &kind) {
        QList<int> result;
        for (const auto &value : mutation.value(QStringLiteral("created_objects")).toArray()) {
            const auto object = value.toObject().value(QStringLiteral("object")).toObject();
            if (object.value(QStringLiteral("kind")).toString() == kind)
                result.append(object.value(QStringLiteral("id")).toInt(-1));
        }
        return result;
    }

    struct PublicEditingFixture {
        Automation::TrackId trackId;
        Automation::ClipId scalarClipId;
        Automation::ClipId noteClipId;
        Automation::ClipId mixClipId;
        QList<Automation::NoteId> noteIds;
    };

    std::optional<QJsonObject> invokeSchemaValid(Automation::PublicAutomationRegistry &registry,
                                                 const QString &operationId,
                                                 const QJsonObject &arguments,
                                                 const QString &label) {
        const auto result = registry.invoke(
            operationId, arguments, {.clientId = QStringLiteral("registry-l3-") + operationId});
        reportFailure(operationId, result);
        const auto *contract = AutomationWire::findPublicTool(operationId);
        bool schemaValid = false;
        if (result && contract) {
            const auto validation =
                AutomationWire::validateJsonValue(result.get(), contract->outputSchema);
            schemaValid = validation.valid();
            if (!schemaValid && !validation.issues.isEmpty()) {
                const auto &issue = validation.issues.first();
                QTextStream(stderr)
                    << "DETAIL " << operationId << " output schema: " << issue.schemaPath << ", "
                    << issue.instancePath << ", " << issue.message
                    << ", output=" << QJsonDocument(result.get()).toJson(QJsonDocument::Compact)
                    << Qt::endl;
            }
        }
        expect(schemaValid, label + QStringLiteral(" must return its declared output schema"));
        return result ? std::optional<QJsonObject>(result.get()) : std::nullopt;
    }

    void verifyAudioPathUpdateRouting(Automation::PublicAutomationRegistry &registry,
                                      Automation::CoreRuntime &runtime,
                                      const QString &directoryPath,
                                      AudioPathUpdateTestControl &control) {
        const auto path = QDir(directoryPath).absoluteFilePath(QStringLiteral("path-update.wav"));
        QFile file(path);
        expect(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write("audio") == 5,
               QStringLiteral("audio path update fixture must be writable"));
        file.close();

        const auto document = runtime.documentVersion();
        const auto arguments = mergeCommandArguments(document, {
                                                                   {QStringLiteral("clip_id"), 42  },
                                                                   {QStringLiteral("path"),    path},
        });
        const auto relocated =
            invokeSchemaValid(registry, QStringLiteral("audio_clips.relocate"), arguments,
                              QStringLiteral("audio path relocation routing"));
        const auto confirmed =
            invokeSchemaValid(registry, QStringLiteral("audio_clips.confirm_path"), arguments,
                              QStringLiteral("audio path confirmation routing"));

        const auto canonicalPath = QFileInfo(path).canonicalFilePath();
        expect(relocated && confirmed && control.requests.size() == 2 &&
                   control.requests.at(0).mode == Automation::PublicAudioPathUpdateMode::Relocate &&
                   control.requests.at(1).mode == Automation::PublicAudioPathUpdateMode::Confirm &&
                   control.requests.at(0).clipId == Automation::ClipId(42) &&
                   control.requests.at(1).clipId == Automation::ClipId(42) &&
                   control.requests.at(0).canonicalPath == canonicalPath &&
                   control.requests.at(1).canonicalPath == canonicalPath,
               QStringLiteral("audio path updates must delegate canonical asynchronous requests"));
    }

    void verifyAdvancedGuiBindings(Automation::PublicAutomationRegistry &registry,
                                   Automation::CoreRuntime &runtime,
                                   const PublicEditingFixture &fixture,
                                   const EditorViewState &viewState) {
        const auto before = runtime.documentVersion();
        const auto &windowId = runtime.windowId();
        expect(windowId.has_value(), QStringLiteral("GUI binding fixture must have a window"));
        if (!windowId)
            return;
        const QJsonObject window{
            {QStringLiteral("window_id"), windowId->toString()},
        };
        const QJsonObject document{
            {QStringLiteral("window_id"),   windowId->toString()        },
            {QStringLiteral("document_id"), before.documentId.toString()},
        };
        const auto with = [](QJsonObject base, const QJsonObject &fields) {
            for (auto it = fields.constBegin(); it != fields.constEnd(); ++it)
                base.insert(it.key(), it.value());
            return base;
        };

        invokeSchemaValid(registry, QStringLiteral("workspace.get_state"), window,
                          QStringLiteral("workspace.get_state"));
        invokeSchemaValid(registry, QStringLiteral("workspace.set_panel_visibility"),
                          with(window,
                               {
                                   {QStringLiteral("track_panel_visible"), true },
                                   {QStringLiteral("clip_editor_visible"), false}
        }),
                          QStringLiteral("workspace.set_panel_visibility"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.get_state"), document,
                          QStringLiteral("track_panel.get_state"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.set_viewport"),
                          with(document,
                               {
                                   {QStringLiteral("center_tick"),        2400.0},
                                   {QStringLiteral("center_track_index"), 1.0   },
                                   {QStringLiteral("horizontal_scale"),   1.5   },
                                   {QStringLiteral("vertical_scale"),     1.25  }
        }),
                          QStringLiteral("track_panel.set_viewport"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.reveal_clips"),
                          with(document,
                               {
                                   {QStringLiteral("track_id"), fixture.trackId.value()}
        }),
                          QStringLiteral("track_panel.reveal_clips"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.set_auto_page_turn"),
                          with(document,
                               {
                                   {QStringLiteral("enabled"), false}
        }),
                          QStringLiteral("track_panel.set_auto_page_turn"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.select_track"),
                          with(document,
                               {
                                   {QStringLiteral("track_id"), fixture.trackId.value()}
        }),
                          QStringLiteral("track_panel.select_track"));
        invokeSchemaValid(
            registry, QStringLiteral("track_panel.select_clips"),
            with(document,
                 {
                     {QStringLiteral("clip_ids"),
                      QJsonArray{fixture.scalarClipId.value(), fixture.noteClipId.value()}},
                     {QStringLiteral("primary_clip_id"), fixture.scalarClipId.value()     }
        }),
            QStringLiteral("track_panel.select_clips"));
        const auto selectedTrackPanel =
            invokeSchemaValid(registry, QStringLiteral("track_panel.get_state"), document,
                              QStringLiteral("selected track panel state"));
        const auto selectedClipIds =
            selectedTrackPanel
                ? selectedTrackPanel->value(QStringLiteral("selected_clip_ids")).toArray()
                : QJsonArray{};
        expect(selectedTrackPanel && selectedClipIds.size() == 2 &&
                   selectedClipIds.first() == fixture.scalarClipId.value() &&
                   selectedClipIds.last() == fixture.noteClipId.value() &&
                   selectedTrackPanel->value(QStringLiteral("primary_clip_id")) ==
                       fixture.scalarClipId.value(),
               QStringLiteral("track selection order and primary clip must remain independent"));
        const auto invalidPrimaryClip = registry.invoke(
            QStringLiteral("track_panel.select_clips"),
            with(document,
                 {
                     {QStringLiteral("clip_ids"),        QJsonArray{fixture.scalarClipId.value()}},
                     {QStringLiteral("primary_clip_id"), fixture.noteClipId.value()              }
        }));
        expect(!invalidPrimaryClip &&
                   invalidPrimaryClip.getError().code ==
                       Automation::AutomationErrorCode::InvalidArgument &&
                   invalidPrimaryClip.getError().fieldPath == QStringLiteral("primary_clip_id"),
               QStringLiteral("track clip primary must belong to the selected set"));
        invokeSchemaValid(registry, QStringLiteral("track_panel.clear_selection"),
                          with(document,
                               {
                                   {QStringLiteral("target"), QStringLiteral("clips")}
        }),
                          QStringLiteral("track_panel.clear_selection"));

        const auto initialClipEditor =
            invokeSchemaValid(registry, QStringLiteral("clip_editor.get_state"), document,
                              QStringLiteral("clip_editor.get_state"));
        expect(initialClipEditor &&
                   initialClipEditor->value(QStringLiteral("piano"))
                       .toObject()
                       .value(QStringLiteral("visible"))
                       .toBool() &&
                   initialClipEditor->value(QStringLiteral("parameters"))
                       .toObject()
                       .value(QStringLiteral("visible"))
                       .toBool(),
               QStringLiteral("clip editor subregion visibility must not depend on active focus"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.set_active_clip"),
                          with(document,
                               {
                                   {QStringLiteral("clip_id"), fixture.noteClipId.value()}
        }),
                          QStringLiteral("clip_editor.set_active_clip"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.set_time_viewport"),
                          with(document,
                               {
                                   {QStringLiteral("center_tick"),      3600.0},
                                   {QStringLiteral("horizontal_scale"), 2.0   }
        }),
                          QStringLiteral("clip_editor.set_time_viewport"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.set_auto_page_turn"),
                          with(document,
                               {
                                   {QStringLiteral("enabled"), false}
        }),
                          QStringLiteral("clip_editor.set_auto_page_turn"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.show_region"),
                          with(document,
                               {
                                   {QStringLiteral("region"), QStringLiteral("parameters")}
        }),
                          QStringLiteral("clip_editor.show_region"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.piano.set_pitch_viewport"),
                          with(document,
                               {
                                   {QStringLiteral("center_key_index"), 64.0},
                                   {QStringLiteral("vertical_scale"),   1.75}
        }),
                          QStringLiteral("clip_editor.piano.set_pitch_viewport"));
        invokeSchemaValid(
            registry, QStringLiteral("clip_editor.piano.reveal_notes"),
            with(document,
                 {
                     {QStringLiteral("note_ids"), QJsonArray{fixture.noteIds.first().value()}}
        }),
            QStringLiteral("clip_editor.piano.reveal_notes"));
        for (const auto &[name, mode] : {
                 std::pair{QStringLiteral("draw_note"),      EditorViewGlobal::DrawNote     },
                 std::pair{QStringLiteral("modulate_pitch"), EditorViewGlobal::ModulatePitch}
        }) {
            const auto changed =
                invokeSchemaValid(registry, QStringLiteral("clip_editor.piano.set_edit_mode"),
                                  with(document,
                                       {
                                           {QStringLiteral("mode"), name}
            }),
                                  QStringLiteral("piano edit mode: %1").arg(name));
            QVERIFY(changed);
            QCOMPARE(viewState.pianoRoll.editMode, mode);
            const auto state = invokeSchemaValid(registry, QStringLiteral("clip_editor.get_state"),
                                                 document, QStringLiteral("piano mode readback"));
            QVERIFY(state);
            QCOMPARE(state->value(QStringLiteral("piano"))
                         .toObject()
                         .value(QStringLiteral("edit_mode"))
                         .toString(),
                     name);
        }
        invokeSchemaValid(
            registry, QStringLiteral("clip_editor.piano.set_quantize"),
            with(document,
                 {
                     {QStringLiteral("quantize"), 16  },
                     {QStringLiteral("enabled"),  true}
        }),
            QStringLiteral("clip_editor.piano.set_quantize"));
        invokeSchemaValid(
            registry, QStringLiteral("clip_editor.piano.select_notes"),
            with(document,
                 {
                     {QStringLiteral("note_ids"),
                      QJsonArray{fixture.noteIds.first().value(), fixture.noteIds.last().value()}},
                     {QStringLiteral("primary_note_id"), fixture.noteIds.first().value()         }
        }),
            QStringLiteral("clip_editor.piano.select_notes"));
        const auto selectedClipEditor =
            invokeSchemaValid(registry, QStringLiteral("clip_editor.get_state"), document,
                              QStringLiteral("selected clip editor state"));
        const auto selectedPiano =
            selectedClipEditor ? selectedClipEditor->value(QStringLiteral("piano")).toObject()
                               : QJsonObject{};
        const auto selectedNoteIds =
            selectedPiano.value(QStringLiteral("selected_note_ids")).toArray();
        expect(selectedClipEditor && selectedNoteIds.first() == fixture.noteIds.first().value() &&
                   selectedNoteIds.last() == fixture.noteIds.last().value() &&
                   selectedPiano.value(QStringLiteral("primary_note_id")) ==
                       fixture.noteIds.first().value(),
               QStringLiteral("piano selection order and primary note must remain independent"));
        const auto invalidPrimaryNote = registry.invoke(
            QStringLiteral("clip_editor.piano.select_notes"),
            with(document,
                 {
                     {QStringLiteral("note_ids"),        QJsonArray{fixture.noteIds.first().value()}},
                     {QStringLiteral("primary_note_id"), fixture.noteIds.last().value()             }
        }));
        expect(!invalidPrimaryNote &&
                   invalidPrimaryNote.getError().code ==
                       Automation::AutomationErrorCode::InvalidArgument &&
                   invalidPrimaryNote.getError().fieldPath == QStringLiteral("primary_note_id"),
               QStringLiteral("piano primary note must belong to the selected set"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.piano.clear_selection"), document,
                          QStringLiteral("clip_editor.piano.clear_selection"));

        invokeSchemaValid(registry, QStringLiteral("clip_editor.parameters.set_foreground"),
                          with(document,
                               {
                                   {QStringLiteral("parameter"), QStringLiteral("breathiness")}
        }),
                          QStringLiteral("clip_editor.parameters.set_foreground"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.parameters.set_background"),
                          with(document,
                               {
                                   {QStringLiteral("parameter"), QStringLiteral("tension")}
        }),
                          QStringLiteral("clip_editor.parameters.set_background"));
        const auto invalidForegroundParameter = registry.invoke(
            QStringLiteral("clip_editor.parameters.set_foreground"),
            with(document, {
                               {QStringLiteral("parameter"), QStringLiteral("pitch")}
        }));
        const auto invalidBackgroundParameter = registry.invoke(
            QStringLiteral("clip_editor.parameters.set_background"),
            with(document, {
                               {QStringLiteral("parameter"), QStringLiteral("speaker_mix")}
        }));
        expect(!invalidForegroundParameter && !invalidBackgroundParameter &&
                   invalidForegroundParameter.getError().code ==
                       Automation::AutomationErrorCode::InvalidArgument &&
                   invalidBackgroundParameter.getError().code ==
                       Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral(
                   "parameter GUI schemas must reject unsupported foreground/background values"));
        invokeSchemaValid(registry, QStringLiteral("clip_editor.parameters.swap"), document,
                          QStringLiteral("clip_editor.parameters.swap"));
        using ParameterMode = EditorViewGlobal::ParameterEditMode;
        for (const auto &[name, mode] : {
                 std::pair{QStringLiteral("shape"),  ParameterMode::Shape },
                 std::pair{QStringLiteral("scale"),  ParameterMode::Scale },
                 std::pair{QStringLiteral("anchor"), ParameterMode::Anchor}
        }) {
            const auto changed =
                invokeSchemaValid(registry, QStringLiteral("clip_editor.parameters.set_tool"),
                                  with(document,
                                       {
                                           {QStringLiteral("tool"), name}
            }),
                                  QStringLiteral("parameter edit tool: %1").arg(name));
            QVERIFY(changed);
            QCOMPARE(viewState.parameters.editMode, mode);
            const auto state =
                invokeSchemaValid(registry, QStringLiteral("clip_editor.get_state"), document,
                                  QStringLiteral("parameter tool readback"));
            QVERIFY(state);
            QCOMPARE(state->value(QStringLiteral("parameters"))
                         .toObject()
                         .value(QStringLiteral("tool"))
                         .toString(),
                     name);
        }
        invokeSchemaValid(registry, QStringLiteral("clip_editor.parameters.set_value_viewport"),
                          with(document,
                               {
                                   {QStringLiteral("center_ratio"),   0.75},
                                   {QStringLiteral("vertical_scale"), 2.0 }
        }),
                          QStringLiteral("clip_editor.parameters.set_value_viewport"));

        expect(
            runtime.documentVersion() == before,
            QStringLiteral("all L3 GUI bindings must leave document revision and History intact"));
    }

    void verifyAdvancedApplicationBindings(Automation::PublicAutomationRegistry &registry,
                                           Automation::CoreRuntime &runtime,
                                           Automation::AdmissionController &admission,
                                           const QString &builtinLyricRuleId,
                                           const QString &customLyricRuleId,
                                           PackageRefreshTestControl &refreshControl) {
        const auto before = runtime.documentVersion();
        const auto query = invokeSchemaValid(
            registry, QStringLiteral("settings.query"),
            QJsonObject{
                {QStringLiteral("domains"),
                 QJsonArray{QStringLiteral("audio_device"), QStringLiteral("render")}}
        },
            QStringLiteral("filtered settings query"));
        const auto queriedDomains =
            query ? query->value(QStringLiteral("domains")).toObject() : QJsonObject{};
        const auto audioBefore = queriedDomains.value(QStringLiteral("audio_device"))
                                     .toObject()
                                     .value(QStringLiteral("configured"));
        const auto renderBefore = queriedDomains.value(QStringLiteral("render"))
                                      .toObject()
                                      .value(QStringLiteral("configured"));
        expect(queriedDomains.size() == 2 && !audioBefore.isUndefined() &&
                   !renderBefore.isUndefined(),
               QStringLiteral("settings.query must return only requested domains"));

        struct SettingsUpdate {
            const char *operationId;
            QJsonObject arguments;
        };

        const QJsonArray defaultLyrics{
            QJsonObject{{QStringLiteral("language_id"), QStringLiteral("en")},
                        {QStringLiteral("lyric"), QStringLiteral("ah")}},
            QJsonObject{{QStringLiteral("language_id"), QStringLiteral("zh")},
                        {QStringLiteral("lyric"), QStringLiteral("啦")}},
        };
        const QList<SettingsUpdate> updates{
            {"settings.ui_language.update",
             {{QStringLiteral("ui_language"), QStringLiteral("zh_CN")}}                                        },
            {"settings.singing.update",
             {{QStringLiteral("default_language"), QStringLiteral("zh")},
              {QStringLiteral("default_lyrics"), defaultLyrics}}                                               },
            {"settings.theme.update",
             {{QStringLiteral("theme_id"), QStringLiteral("lite")},
              {QStringLiteral("theme_mode"), QStringLiteral("dark")}}},
            {"settings.audio_device.update",
             {{QStringLiteral("gain"), 0.5}, {QStringLiteral("validate_only"), true}}                          },
            {"settings.playback_behavior.update",        {{QStringLiteral("behavior"), 1}}                     },
            {"settings.compute_device.update",
             {{QStringLiteral("execution_provider"), QStringLiteral("CPU")},
              {QStringLiteral("validate_only"), true}}                                                         },
            {"settings.render.update",                   {{QStringLiteral("depth"), 0.5}}                      },
            {"settings.singer_session_retention.update", {{QStringLiteral("capacity"), 4}}                     },
        };
        for (const auto &update : updates) {
            invokeSchemaValid(registry, QString::fromLatin1(update.operationId), update.arguments,
                              QString::fromLatin1(update.operationId));
        }
        const auto settingsAfter = runtime.settings().getSettings();
        QVERIFY(settingsAfter);
        const QMap<QString, QString> expectedLyrics{
            {QStringLiteral("en"), QStringLiteral("ah")},
            {QStringLiteral("zh"), QStringLiteral("啦")},
        };
        QCOMPARE(settingsAfter.get().general.defaultLyrics, expectedLyrics);
        const auto singingQuery = invokeSchemaValid(
            registry, QStringLiteral("settings.query"),
            QJsonObject{
                {QStringLiteral("domains"), QJsonArray{QStringLiteral("singing")}}
        },
            QStringLiteral("updated default lyrics query"));
        QVERIFY(singingQuery);
        const auto singingConfigured = singingQuery->value(QStringLiteral("domains"))
                                           .toObject()
                                           .value(QStringLiteral("singing"))
                                           .toObject()
                                           .value(QStringLiteral("configured"))
                                           .toObject();
        QCOMPARE(singingConfigured.value(QStringLiteral("default_language")).toString(),
                 QStringLiteral("zh"));
        QCOMPARE(singingConfigured.value(QStringLiteral("default_lyrics")).toArray(),
                 defaultLyrics);
        invokeSchemaValid(registry, QStringLiteral("settings.audio_device.update"),
                          QJsonObject{
                              {QStringLiteral("device_name"),   QString()},
                              {QStringLiteral("validate_only"), true     },
        },
                          QStringLiteral("default audio device update"));
        const auto sparseAudio =
            invokeSchemaValid(registry, QStringLiteral("settings.audio_device.update"),
                              QJsonObject{
                                  {QStringLiteral("gain"), 0.5}
        },
                              QStringLiteral("sparse audio update"));
        expect(sparseAudio && sparseAudio->value(QStringLiteral("configured"))
                                      .toObject()
                                      .value(QStringLiteral("device_name")) ==
                                  audioBefore.toObject().value(QStringLiteral("device_name")),
               QStringLiteral("sparse settings updates must preserve omitted fields"));
        const auto sparseRender =
            invokeSchemaValid(registry, QStringLiteral("settings.render.update"),
                              QJsonObject{
                                  {QStringLiteral("depth"), 0.5}
        },
                              QStringLiteral("sparse render update"));
        expect(sparseRender && sparseRender->value(QStringLiteral("configured"))
                                       .toObject()
                                       .value(QStringLiteral("sampling_steps")) ==
                                   renderBefore.toObject().value(QStringLiteral("sampling_steps")),
               QStringLiteral("sparse render updates must preserve omitted fields"));
        const auto emptyUpdate =
            registry.invoke(QStringLiteral("settings.theme.update"), QJsonObject{});
        expect(!emptyUpdate &&
                   emptyUpdate.getError().code == Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral("settings updates must reject an empty patch"));
        const auto unknownDomain = registry.invoke(
            QStringLiteral("settings.query"),
            QJsonObject{
                {QStringLiteral("domains"), QJsonArray{QStringLiteral("automation")}}
        });
        expect(!unknownDomain && unknownDomain.getError().code ==
                                     Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral("settings.query must reject a non-public domain"));
        const auto unknownLanguage =
            registry.invoke(QStringLiteral("settings.ui_language.update"),
                            QJsonObject{
                                {QStringLiteral("ui_language"), QStringLiteral("not-installed")}
        });
        expect(!unknownLanguage && unknownLanguage.getError().code ==
                                       Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral("settings updates must reject values absent from settings.query"));

        const auto packages = invokeSchemaValid(registry, QStringLiteral("packages.list"), {},
                                                QStringLiteral("packages.list"));
        const auto packageItems =
            packages ? packages->value(QStringLiteral("packages")).toArray() : QJsonArray{};
        bool packagePathsRedacted = packageItems.size() == 2;
        for (const auto &item : packageItems) {
            packagePathsRedacted &=
                item.toObject().value(QStringLiteral("canonical_path")).isNull();
        }
        expect(packagePathsRedacted,
               QStringLiteral("packages.list must redact paths outside the allowed roots"));
        const auto localizedPackages = invokeSchemaValid(
            registry, QStringLiteral("packages.list"),
            QJsonObject{
                {QStringLiteral("query"), QStringLiteral("Localized Registry Vendor")}
        },
            QStringLiteral("localized packages.list"));
        const auto localizedPackageItems =
            localizedPackages ? localizedPackages->value(QStringLiteral("packages")).toArray()
                              : QJsonArray{};
        bool localizedPackageProjection = localizedPackageItems.size() == 2;
        for (const auto &item : localizedPackageItems) {
            const auto object = item.toObject();
            localizedPackageProjection &=
                !object.contains(QStringLiteral("name")) &&
                object.value(QStringLiteral("vendor")) == QStringLiteral("Registry Vendor") &&
                object.value(QStringLiteral("display_vendor")) ==
                    QStringLiteral("Localized Registry Vendor");
        }
        expect(localizedPackageProjection,
               QStringLiteral("packages.list must search localized vendors without a fake name"));
        const auto package = invokeSchemaValid(
            registry, QStringLiteral("packages.describe"),
            QJsonObject{
                {QStringLiteral("package_id"), QStringLiteral("registry-package")}
        },
            QStringLiteral("packages.describe"));
        expect(package && package->value(QStringLiteral("package"))
                              .toObject()
                              .value(QStringLiteral("canonical_path"))
                              .isNull(),
               QStringLiteral("packages.describe must redact paths outside the allowed roots"));
        const auto versionedPackage = invokeSchemaValid(
            registry, QStringLiteral("packages.describe"),
            QJsonObject{
                {QStringLiteral("package_id"), QStringLiteral("registry-package")},
                {QStringLiteral("version"),    QStringLiteral("1.0")             },
        },
            QStringLiteral("versioned packages.describe"));
        expect(versionedPackage &&
                   versionedPackage->value(QStringLiteral("package"))
                           .toObject()
                           .value(QStringLiteral("version")) == QStringLiteral("1.0"),
               QStringLiteral("packages.describe must accept an explicit installed version"));
        const auto versionedPackageSnapshot =
            versionedPackage ? versionedPackage->value(QStringLiteral("package")).toObject()
                             : QJsonObject{};
        expect(versionedPackageSnapshot.value(QStringLiteral("vendor")) ==
                       QStringLiteral("Registry Vendor") &&
                   versionedPackageSnapshot.value(QStringLiteral("display_vendor")) ==
                       QStringLiteral("Localized Registry Vendor") &&
                   versionedPackageSnapshot.value(QStringLiteral("localized_vendor"))
                           .toObject()
                           .value(QStringLiteral("en")) ==
                       QStringLiteral("Localized Registry Vendor") &&
                   versionedPackageSnapshot.value(QStringLiteral("description")) ==
                       QStringLiteral("Registry Description") &&
                   versionedPackageSnapshot.value(QStringLiteral("display_description")) ==
                       QStringLiteral("Localized Registry Description") &&
                   versionedPackageSnapshot.value(QStringLiteral("localized_description"))
                           .toObject()
                           .value(QStringLiteral("en")) ==
                       QStringLiteral("Localized Registry Description") &&
                   versionedPackageSnapshot.value(QStringLiteral("license")) ==
                       QStringLiteral("Registry License") &&
                   versionedPackageSnapshot.value(QStringLiteral("display_license")) ==
                       QStringLiteral("Localized Registry License") &&
                   versionedPackageSnapshot.value(QStringLiteral("localized_license"))
                           .toObject()
                           .value(QStringLiteral("en")) ==
                       QStringLiteral("Localized Registry License"),
               QStringLiteral(
                   "packages.describe must expose default, display, and localized metadata"));
        const auto unknownPackage =
            registry.invoke(QStringLiteral("packages.describe"),
                            QJsonObject{
                                {QStringLiteral("package_id"), QStringLiteral("not-installed")}
        });
        expect(!unknownPackage &&
                   unknownPackage.getError().code == Automation::AutomationErrorCode::NotFound,
               QStringLiteral("packages.describe must report an unknown installed package"));
        const auto validatedRefresh = registry.invoke(QStringLiteral("packages.refresh"),
                                                      QJsonObject{
                                                          {QStringLiteral("validate_only"), true}
        });
        expect(!validatedRefresh && validatedRefresh.getError().code ==
                                        Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral("package refresh must reject unsupported validate-only input"));
        const auto refresh = invokeSchemaValid(registry, QStringLiteral("packages.refresh"), {},
                                               QStringLiteral("package refresh"));
        if (!refresh)
            return;
        const auto taskId = refresh->value(QStringLiteral("task_id")).toString();
        const QJsonObject applicationTask{
            {QStringLiteral("scope"),   QStringLiteral("application")},
            {QStringLiteral("task_id"), taskId                       },
        };
        const auto task = invokeSchemaValid(registry, QStringLiteral("tasks.get"), applicationTask,
                                            QStringLiteral("application task get"));
        const auto refreshFailures = task ? task->value(QStringLiteral("application_result"))
                                                .toObject()
                                                .value(QStringLiteral("failures"))
                                                .toArray()
                                          : QJsonArray{};
        expect(
            task && task->value(QStringLiteral("scope")) == QStringLiteral("application") &&
                task->value(QStringLiteral("document")).isNull() &&
                task->value(QStringLiteral("state")) == QStringLiteral("succeeded") &&
                refreshFailures.size() == 1 &&
                refreshFailures.first().toObject().value(QStringLiteral("path")).isNull() &&
                !refreshFailures.first()
                     .toObject()
                     .value(QStringLiteral("reason"))
                     .toString()
                     .contains(refreshControl.privatePath),
            QStringLiteral(
                "package refresh must redact structured and free-text paths before task output"));
        const auto applicationTasks =
            invokeSchemaValid(registry, QStringLiteral("tasks.list"),
                              QJsonObject{
                                  {QStringLiteral("scope"), QStringLiteral("application")}
        },
                              QStringLiteral("application tasks list"));
        expect(
            applicationTasks && applicationTasks->value(QStringLiteral("document")).isNull() &&
                applicationTasks->value(QStringLiteral("tasks")).toArray().size() == 1,
            QStringLiteral("tasks.list must expose application tasks only in application scope"));
        const auto documentTasks =
            invokeSchemaValid(registry, QStringLiteral("tasks.list"),
                              QJsonObject{
                                  {QStringLiteral("scope"),       QStringLiteral("document")  },
                                  {QStringLiteral("document_id"), before.documentId.toString()}
        },
                              QStringLiteral("document tasks list"));
        expect(documentTasks && documentTasks->value(QStringLiteral("tasks")).toArray().isEmpty(),
               QStringLiteral("document task scope must not leak application tasks"));

        const auto progressingTask = runtime.automationTasks().createApplicationTask(
            Automation::OperationIds::packages::refresh);
        const auto siblingTask = runtime.automationTasks().createApplicationTask(
            Automation::OperationIds::packages::refresh);
        const auto firstTaskPage =
            invokeSchemaValid(registry, QStringLiteral("tasks.list"),
                              QJsonObject{
                                  {QStringLiteral("scope"), QStringLiteral("application")},
                                  {QStringLiteral("limit"), 1                            },
        },
                              QStringLiteral("first application task page"));
        const auto taskCursor = firstTaskPage
                                    ? firstTaskPage->value(QStringLiteral("next_cursor")).toString()
                                    : QString();
        const auto progressUpdated =
            runtime.automationTasks().markRunning(progressingTask.taskId) &&
            runtime.automationTasks().updateProgress(
                progressingTask.taskId,
                {.minimum = 0, .maximum = 100, .value = 50, .indeterminate = false});
        const auto secondTaskPage =
            invokeSchemaValid(registry, QStringLiteral("tasks.list"),
                              QJsonObject{
                                  {QStringLiteral("scope"),  QStringLiteral("application")},
                                  {QStringLiteral("limit"),  1                            },
                                  {QStringLiteral("cursor"), taskCursor                   },
        },
                              QStringLiteral("second application task page after progress"));
        expect(firstTaskPage && !taskCursor.isEmpty() && progressUpdated && secondTaskPage &&
                   secondTaskPage->value(QStringLiteral("tasks")).toArray().size() == 1,
               QStringLiteral(
                   "tasks.list cursor must survive progress updates when membership is stable"));
        runtime.automationTasks().cancel(progressingTask.taskId);
        runtime.automationTasks().cancel(siblingTask.taskId);

        refreshControl.deferNext = true;
        const auto cancelableRefresh =
            invokeSchemaValid(registry, QStringLiteral("packages.refresh"), {},
                              QStringLiteral("cancelable package refresh"));
        if (!cancelableRefresh)
            return;
        const auto cancelableTaskId =
            cancelableRefresh->value(QStringLiteral("task_id")).toString();
        const QJsonObject cancelableTask{
            {QStringLiteral("scope"),   QStringLiteral("application")},
            {QStringLiteral("task_id"), cancelableTaskId             },
        };
        const auto cancelRequested =
            invokeSchemaValid(registry, QStringLiteral("tasks.cancel"), cancelableTask,
                              QStringLiteral("cancel package refresh"));
        const bool commitRejected =
            refreshControl.pendingCommitGate && !refreshControl.pendingCommitGate();
        refreshControl.pendingCommitGate = {};
        refreshControl.pendingCompletion = {};
        const auto canceledTask =
            invokeSchemaValid(registry, QStringLiteral("tasks.get"), cancelableTask,
                              QStringLiteral("canceled package refresh task"));
        expect(cancelRequested &&
                   cancelRequested->value(QStringLiteral("state")) ==
                       QStringLiteral("cancel_requested") &&
                   commitRejected && canceledTask &&
                   canceledTask->value(QStringLiteral("state")) == QStringLiteral("canceled") &&
                   !canceledTask->contains(QStringLiteral("application_result")),
               QStringLiteral(
                   "packages.refresh cancellation must close its commit gate before publication"));
        QCOMPARE(admission.snapshot().backgroundTasks, 0);

        refreshControl.failNext = true;
        const auto failedRefresh = invokeSchemaValid(registry, QStringLiteral("packages.refresh"),
                                                     {}, QStringLiteral("failed package refresh"));
        if (!failedRefresh)
            return;
        const QJsonObject failedTaskInput{
            {QStringLiteral("scope"),   QStringLiteral("application")                             },
            {QStringLiteral("task_id"), failedRefresh->value(QStringLiteral("task_id")).toString()},
        };
        const auto failedTask =
            invokeSchemaValid(registry, QStringLiteral("tasks.get"), failedTaskInput,
                              QStringLiteral("failed package refresh task"));
        const auto publicError =
            failedTask ? failedTask->value(QStringLiteral("error")).toObject() : QJsonObject{};
        expect(
            failedTask && failedTask->value(QStringLiteral("state")) == QStringLiteral("failed") &&
                !publicError.value(QStringLiteral("message"))
                     .toString()
                     .contains(refreshControl.privatePath),
            QStringLiteral("package refresh errors must not expose unauthorized absolute paths"));

        invokeSchemaValid(registry, QStringLiteral("lyric_rules.list"),
                          QJsonObject{
                              {QStringLiteral("include_disabled"), true}
        },
                          QStringLiteral("lyric rules list"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.create"),
                          QJsonObject{
                              {QStringLiteral("kind"),          QStringLiteral("splitter")        },
                              {QStringLiteral("name"),          QStringLiteral("Registry Draft")  },
                              {QStringLiteral("regexes"),       QJsonArray{QStringLiteral("[,.]")}},
                              {QStringLiteral("validate_only"), true                              }
        },
                          QStringLiteral("lyric rule create"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.create"),
                          QJsonObject{
                              {QStringLiteral("kind"),          QStringLiteral("tagger")         },
                              {QStringLiteral("name"),          QStringLiteral("Registry Tagger")},
                              {QStringLiteral("language"),      QStringLiteral("en")             },
                              {QStringLiteral("entries"),
                               QJsonArray{QJsonObject{
                                   {QStringLiteral("type"), QStringLiteral("array")},
                                   {QStringLiteral("value"), QJsonArray{QStringLiteral("star")}},
                                   {QStringLiteral("tag"), QStringLiteral("word")},
                                   {QStringLiteral("discard"), false},
                               }}                                                                },
                              {QStringLiteral("validate_only"), true                             },
        },
                          QStringLiteral("tagger lyric rule create"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.update"),
                          QJsonObject{
                              {QStringLiteral("rule_id"),       customLyricRuleId                 },
                              {QStringLiteral("name"),          QStringLiteral("Registry Renamed")},
                              {QStringLiteral("validate_only"), true                              }
        },
                          QStringLiteral("lyric rule update"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.set_enabled"),
                          QJsonObject{
                              {QStringLiteral("rule_id"), builtinLyricRuleId},
                              {QStringLiteral("enabled"), false             },
        },
                          QStringLiteral("lyric rule set enabled"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.move"),
                          QJsonObject{
                              {QStringLiteral("rule_id"),  customLyricRuleId},
                              {QStringLiteral("position"), 0                },
        },
                          QStringLiteral("lyric rule move"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.delete"),
                          QJsonObject{
                              {QStringLiteral("rule_id"), customLyricRuleId},
        },
                          QStringLiteral("lyric rule delete"));
        invokeSchemaValid(registry, QStringLiteral("lyric_rules.test"),
                          QJsonObject{
                              {QStringLiteral("text"), QStringLiteral("hello world")}
        },
                          QStringLiteral("lyric rules test"));
        for (const auto operationId :
             {QStringLiteral("lyric_rules.update"), QStringLiteral("lyric_rules.delete")}) {
            QJsonObject arguments{
                {QStringLiteral("rule_id"), builtinLyricRuleId}
            };
            if (operationId.endsWith(QStringLiteral("update")))
                arguments.insert(QStringLiteral("name"), QStringLiteral("Forbidden"));
            const auto result = registry.invoke(operationId, arguments);
            expect(!result &&
                       result.getError().code == Automation::AutomationErrorCode::InvalidArgument &&
                       result.getError().fieldPath.endsWith(QStringLiteral("rule_id")),
                   operationId + QStringLiteral(" must reject writes to built-in rule content"));
        }
        expect(runtime.documentVersion() == before,
               QStringLiteral("all L3 application bindings must leave document revision intact"));
    }

    void verifyPackageRefreshLifetime(Automation::CoreRuntime &runtime,
                                      Automation::AutomationAccessPolicy &access,
                                      Automation::AutomationFileGuard &fileGuard,
                                      Automation::AdmissionController &admission,
                                      PackageRefreshTestControl &refreshControl) {
        refreshControl.deferNext = true;
        QString taskId;
        {
            Automation::PublicAutomationRegistry transientRegistry(runtime, access, fileGuard,
                                                                   admission);
            const auto started = transientRegistry.invoke(QStringLiteral("packages.refresh"), {});
            expect(bool(started), QStringLiteral("transient registry refresh must start"));
            if (started)
                taskId = started.get().value(QStringLiteral("task_id")).toString();
        }

        const bool rejectedAfterDestruction =
            refreshControl.pendingCommitGate && !refreshControl.pendingCommitGate();
        if (refreshControl.pendingCompletion) {
            refreshControl.pendingCompletion(Automation::PackageRefreshResultDto{
                .packages = 1,
                .failures = {{refreshControl.privatePath, QStringLiteral("late result from %1")
                                                              .arg(refreshControl.privatePath)}},
            });
        }
        refreshControl.pendingCommitGate = {};
        refreshControl.pendingCompletion = {};

        const auto snapshot =
            runtime.automationTasks().getApplication(Automation::TaskId::fromString(taskId));
        expect(rejectedAfterDestruction && snapshot &&
                   snapshot.get().state == Automation::AutomationTaskState::Running &&
                   !snapshot.get().applicationResult,
               QStringLiteral(
                   "destroyed registries must reject commit and discard late package callbacks"));
        runtime.automationTasks().cancel(Automation::TaskId::fromString(taskId));
    }

    void verifyMidiPreviewSelection(Automation::PublicAutomationRegistry &registry,
                                    AutomationTestSupport::TestRuntime &fixture,
                                    const QString &directoryPath,
                                    const MidiExportTestControl &control) {
        auto &runtime = fixture.runtime();
        Automation::ClipDraftDto singing;
        singing.properties.name = QStringLiteral("Singing");
        singing.properties.length = 480;
        singing.properties.clipLen = 480;
        auto audio = singing;
        audio.type = Automation::ClipDraftDto::Type::Audio;
        audio.properties.name = QStringLiteral("Reference audio");
        audio.properties.start = 480;
        audio.audioPath = QDir(directoryPath).filePath(QStringLiteral("missing-reference.wav"));
        audio.audioPathStatus = AudioClip::PathStatus::Missing;
        auto later = singing;
        later.properties.start = 960;
        Automation::TrackDraftDto lead;
        lead.name = QStringLiteral("Lead");
        lead.clips = {singing, audio, later};
        Automation::TrackDraftDto backing;
        backing.name = QStringLiteral("Backing");
        backing.clips = {singing, later};
        auto document = Automation::DocumentAutomationFacade::newDocumentDraft(false);
        document.tracks = {lead, backing};
        const auto committed = runtime.documents().commitNewDocument(
            {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
            document);
        QVERIFY2(committed,
                 qPrintable(committed
                                ? QString{}
                                : QStringLiteral("%1 (%2): %3")
                                      .arg(Automation::errorCodeName(committed.getError().code),
                                           committed.getError().fieldPath,
                                           committed.getError().message)));
        fixture.history()->reset();
        const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
        QVERIFY(project);
        const auto &first = project.get().tracks.at(0);
        const auto &second = project.get().tracks.at(1);
        const QJsonArray tracks{first.id.value(), second.id.value()};
        const QJsonArray singingClips{first.clips.at(0).id.value(), first.clips.at(2).id.value(),
                                      second.clips.at(0).id.value(), second.clips.at(1).id.value()};
        const QJsonArray selectedClips{first.clips.at(0).id.value(), first.clips.at(2).id.value(),
                                       second.clips.at(1).id.value()};
        const auto before = runtime.documentVersion();
        const auto beforeModel = TestSupport::projectSnapshot(fixture.model());
        const auto capabilities =
            registry.invoke(QStringLiteral("exports.midi.get_capabilities"),
                            {
                                {QStringLiteral("document_id"), before.documentId.toString()}
        });
        QVERIFY2(capabilities,
                 qPrintable(capabilities ? QString{} : capabilities.getError().message));
        const auto available = capabilities.get().value(QStringLiteral("capabilities")).toObject();
        QCOMPARE(available.value(QStringLiteral("track_ids")).toArray(), tracks);
        QCOMPARE(available.value(QStringLiteral("clip_ids")).toArray(), singingClips);
        const auto reference =
            registry.invoke(QStringLiteral("clips.get"),
                            {
                                {QStringLiteral("document_id"), before.documentId.toString()},
                                {QStringLiteral("clip_id"),     first.clips.at(1).id.value()}
        });
        QVERIFY2(reference, qPrintable(reference ? QString{} : reference.getError().message));
        const auto referenceClip = reference.get().value(QStringLiteral("snapshot")).toObject();
        QCOMPARE(referenceClip.value(QStringLiteral("type")).toString(), QStringLiteral("audio"));
        QVERIFY(referenceClip.value(QStringLiteral("voice_context")).isNull());

        const auto path = QDir(directoryPath).filePath(QStringLiteral("selection.mid"));
        const QByteArray previousFile("Previously published MIDI");
        QFile output(path);
        QVERIFY(output.open(QIODevice::WriteOnly));
        QCOMPARE(output.write(previousFile), qint64(previousFile.size()));
        output.close();
        QJsonObject options{
            {QStringLiteral("track_ids"),               QJsonArray{first.id.value()}},
            {QStringLiteral("clip_ids"),
             QJsonArray{first.clips.at(0).id.value(), second.clips.at(1).id.value()}},
            {QStringLiteral("include_tempo"),           false                       },
            {QStringLiteral("include_time_signatures"), true                        },
            {QStringLiteral("include_lyrics"),          false                       },
        };
        QJsonObject arguments{
            {QStringLiteral("document_id"), before.documentId.toString()},
            {QStringLiteral("path"),        path                        },
            {QStringLiteral("options"),     options                     },
        };
        const auto validOptions = options;
        const auto preview = registry.invoke(QStringLiteral("exports.midi.preview"), arguments);
        QVERIFY2(preview, qPrintable(preview ? QString{} : preview.getError().message));
        const auto plan = preview.get().value(QStringLiteral("plan")).toObject();
        QCOMPARE(plan.value(QStringLiteral("track_ids")).toArray(), tracks);
        QCOMPARE(plan.value(QStringLiteral("clip_ids")).toArray(), selectedClips);
        QCOMPARE(plan.value(QStringLiteral("targets")).toArray(),
                 QJsonArray{QFileInfo(path).canonicalFilePath()});
        QCOMPARE(plan.value(QStringLiteral("include_tempo")).toBool(), false);
        QCOMPARE(plan.value(QStringLiteral("include_time_signatures")).toBool(), true);
        QCOMPARE(plan.value(QStringLiteral("include_lyrics")).toBool(), false);
        const auto diagnostics = plan.value(QStringLiteral("diagnostics")).toArray();
        QVERIFY(std::any_of(diagnostics.cbegin(), diagnostics.cend(), [](const QJsonValue &value) {
            const auto diagnostic = value.toObject();
            return diagnostic.value(QStringLiteral("code")) == QStringLiteral("target_exists") &&
                   diagnostic.value(QStringLiteral("blocking")).toBool();
        }));

        options.insert(QStringLiteral("clip_ids"), QJsonArray{first.clips.at(1).id.value()});
        arguments.insert(QStringLiteral("options"), options);
        const auto rejected = registry.invoke(QStringLiteral("exports.midi.preview"), arguments);
        QVERIFY(!rejected);
        QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::WrongObjectType);
        QCOMPARE(control.entered.available(), 0);
        QVERIFY(output.open(QIODevice::ReadOnly));
        QCOMPARE(output.readAll(), previousFile);
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QVERIFY(!fixture.history()->canUndo());
        QVERIFY(!fixture.history()->canRedo());
        output.close();

        const auto rejectSelection = [&](const QJsonObject &selection,
                                         Automation::AutomationErrorCode code,
                                         const QString &fieldPath,
                                         std::optional<Automation::ObjectRef> object = {}) {
            const auto version = runtime.documentVersion();
            const auto model = TestSupport::projectSnapshot(fixture.model());
            const auto *undo = fixture.history()->nextUndoEntry();
            const auto canRedo = fixture.history()->canRedo();
            auto request = arguments;
            request.insert(QStringLiteral("options"), selection);
            const auto result = registry.invoke(QStringLiteral("exports.midi.preview"), request);
            QVERIFY(!result);
            QCOMPARE(result.getError().code, code);
            QCOMPARE(result.getError().fieldPath, fieldPath);
            QCOMPARE(result.getError().object, object);
            QCOMPARE(runtime.documentVersion(), version);
            QCOMPARE(TestSupport::projectSnapshot(fixture.model()), model);
            QCOMPARE(fixture.history()->nextUndoEntry(), undo);
            QCOMPARE(fixture.history()->canRedo(), canRedo);
            QCOMPARE(control.entered.available(), 0);
            QFile existing(path);
            QVERIFY(existing.open(QIODevice::ReadOnly));
            QCOMPARE(existing.readAll(), previousFile);
        };

        auto selection = validOptions;
        selection.insert(QStringLiteral("track_ids"),
                         QJsonArray{first.id.value(), first.id.value()});
        rejectSelection(selection, Automation::AutomationErrorCode::InvalidArgument,
                        QStringLiteral("options.track_ids"));
        if (QTest::currentTestFailed())
            return;
        selection = validOptions;
        selection.insert(QStringLiteral("clip_ids"),
                         QJsonArray{first.clips.at(0).id.value(), first.clips.at(0).id.value()});
        rejectSelection(selection, Automation::AutomationErrorCode::InvalidArgument,
                        QStringLiteral("options.clip_ids"));
        if (QTest::currentTestFailed())
            return;

        const auto context = [&] {
            return Automation::CommandContext{.expected = runtime.documentVersion(),
                                              .source = Automation::InvocationSource::Test};
        };
        QVERIFY(runtime.project().removeTracks(context(), {second.id}));
        QVERIFY(runtime.project().removeClips(context(), {first.clips.at(2).id}));
        selection = validOptions;
        selection.insert(QStringLiteral("track_ids"), tracks);
        rejectSelection(selection, Automation::AutomationErrorCode::NotFound, {},
                        Automation::ObjectRef{Automation::ObjectKind::Track, second.id.value()});
        if (QTest::currentTestFailed())
            return;
        selection = validOptions;
        selection.insert(QStringLiteral("clip_ids"),
                         QJsonArray{first.clips.at(0).id.value(), first.clips.at(2).id.value()});
        rejectSelection(
            selection, Automation::AutomationErrorCode::NotFound, {},
            Automation::ObjectRef{Automation::ObjectKind::Clip, first.clips.at(2).id.value()});
        if (QTest::currentTestFailed())
            return;

        QVERIFY(runtime.history().undo(context()));
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        arguments.insert(QStringLiteral("options"), validOptions);
        const auto restored = registry.invoke(QStringLiteral("exports.midi.preview"), arguments);
        QVERIFY2(restored, qPrintable(restored ? QString{} : restored.getError().message));
        const auto restoredPlan = restored.get().value(QStringLiteral("plan")).toObject();
        QCOMPARE(restoredPlan.value(QStringLiteral("track_ids")).toArray(), tracks);
        QCOMPARE(restoredPlan.value(QStringLiteral("clip_ids")).toArray(), selectedClips);
        QCOMPARE(control.entered.available(), 0);
    }

    void verifyMidiExportPublicationGate(Automation::PublicAutomationRegistry &registry,
                                         Automation::CoreRuntime &runtime,
                                         Automation::AdmissionController &admission,
                                         Automation::AutomationFileGuard &fileGuard,
                                         const QString &directoryPath,
                                         MidiExportTestControl &control) {
        for (const auto &outcome :
             {QStringLiteral("succeeded"), QStringLiteral("canceled"), QStringLiteral("revoked"),
              QStringLiteral("closed"), QStringLiteral("replaced")}) {
            const auto document = runtime.documentVersion();
            const bool close = outcome == QStringLiteral("closed");
            const bool retire = close || outcome == QStringLiteral("replaced");
            const auto path =
                QDir(directoryPath).absoluteFilePath(outcome + QStringLiteral(".mid"));
            bool released = false;
            const auto unblock = [&] {
                if (!released) {
                    released = true;
                    control.release.release();
                }
            };
            const auto cleanup = qScopeGuard([&] {
                unblock();
                fileGuard.setConfiguredRoots({directoryPath});
            });
            const auto accepted =
                registry.invoke(QStringLiteral("exports.midi.start"),
                                {
                                    {QStringLiteral("document_id"),      document.documentId.toString()},
                                    {QStringLiteral("path"),             path                          },
                                    {QStringLiteral("options"),          QJsonObject{}                 },
                                    {QStringLiteral("overwrite_policy"), QStringLiteral("reject")      },
            },
                                {.clientId = QStringLiteral("midi-publication-gate")});
            reportFailure(QStringLiteral("exports.midi.start"), accepted);
            QVERIFY2(accepted, qPrintable(outcome));
            const auto taskId = Automation::TaskId::fromString(
                accepted.get().value(QStringLiteral("task_id")).toString());
            QVERIFY2(control.entered.tryAcquire(1, 2000), qPrintable(outcome));
            QVERIFY(!QFileInfo::exists(path));
            if (outcome == QStringLiteral("canceled")) {
                const auto canceled =
                    runtime.automationTasks().requestCancel(document.documentId, taskId);
                QVERIFY(canceled);
                QCOMPARE(canceled.get().state, Automation::AutomationTaskState::CancelRequested);
            } else if (outcome == QStringLiteral("revoked")) {
                QVERIFY(fileGuard.setConfiguredRoots({}));
            } else if (retire) {
                const auto retired =
                    registry.invoke(close ? "documents.close" : "documents.new",
                                    {
                                        {close ? "document_id" : "current_document_id",
                                         document.documentId.toString()                                                       },
                                        {"base_revision",                               static_cast<qint64>(document.revision)},
                                        {"discard_changes",                             true                                  }
                });
                QVERIFY2(retired, qPrintable(retired ? QString{} : retired.getError().message));
            }
            unblock();
            QVERIFY2(waitUntil([&] {
                         return admission.snapshot().backgroundTasks == 0 &&
                                QDir(directoryPath)
                                    .entryList({QStringLiteral(".ds-editor-lite-midi-*.mid")},
                                               QDir::Files | QDir::Hidden)
                                    .isEmpty();
                     }),
                     qPrintable(outcome));
            if (retire) {
                QVERIFY(runtime.documentVersion().documentId != document.documentId);
                QVERIFY(!QFileInfo::exists(path));
                continue;
            }
            QCOMPARE(runtime.documentVersion(), document);
            const auto result = runtime.automationTasks().get(document.documentId, taskId);
            QVERIFY(result);
            if (outcome == QStringLiteral("succeeded")) {
                QCOMPARE(result.get().state, Automation::AutomationTaskState::Succeeded);
                QFile published(path);
                QVERIFY(published.open(QIODevice::ReadOnly));
                QCOMPARE(published.readAll(), QByteArray("midi"));
            } else {
                QVERIFY(!QFileInfo::exists(path));
                if (outcome == QStringLiteral("canceled")) {
                    QCOMPARE(result.get().state, Automation::AutomationTaskState::Canceled);
                } else {
                    QCOMPARE(result.get().state, Automation::AutomationTaskState::Failed);
                    QVERIFY(result.get().error);
                    QCOMPARE(result.get().error->code,
                             Automation::AutomationErrorCode::PermissionDenied);
                }
            }
        }
    }

    void verifyCurrentDocumentSavePolicy(Automation::PublicAutomationRegistry &registry,
                                         AutomationTestSupport::TestRuntime &fixture,
                                         const QString &directoryPath, const int &saveCount) {
        auto &runtime = fixture.runtime();
        const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
        QVERIFY(project);
        QVERIFY(!project.get().tracks.isEmpty());
        QVERIFY(runtime.project().renameTrack(
            {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test},
            project.get().tracks.constFirst().id, QStringLiteral("Edited before saving")));
        const auto before = runtime.documentVersion();
        const auto beforeModel = TestSupport::projectSnapshot(fixture.model());
        const auto *beforeUndo = fixture.history()->nextUndoEntry();
        const auto document = runtime.documents().getDocument(before.documentId);
        QVERIFY(document);
        QVERIFY(!document.get().saved);
        QVERIFY(document.get().path.isEmpty());
        const auto savesBeforePathChoice = saveCount;
        const auto newDocument = [&] {
            const auto current = runtime.documentVersion();
            return registry.invoke(
                QStringLiteral("documents.new"),
                {
                    {QStringLiteral("current_document_id"), current.documentId.toString()        },
                    {QStringLiteral("base_revision"),       static_cast<qint64>(current.revision)},
                    {QStringLiteral("template"),            QStringLiteral("empty")              }
            });
        };
        const auto replace = newDocument();
        QVERIFY(!replace);
        QCOMPARE(replace.getError().code, Automation::AutomationErrorCode::Busy);
        QCOMPARE(replace.getError().fieldPath, QStringLiteral("discard_changes"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QCOMPARE(fixture.history()->nextUndoEntry(), beforeUndo);
        QCOMPARE(saveCount, savesBeforePathChoice);
        const auto withoutPath =
            registry.invoke(QStringLiteral("documents.save"), commandArguments(before));
        QVERIFY(!withoutPath);
        QCOMPARE(withoutPath.getError().code, Automation::AutomationErrorCode::PathRequired);
        QCOMPARE(withoutPath.getError().fieldPath, QStringLiteral("path"));
        QCOMPARE(runtime.documentVersion(), before);
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QCOMPARE(fixture.history()->nextUndoEntry(), beforeUndo);
        QCOMPARE(saveCount, savesBeforePathChoice);
        const auto path =
            QDir(directoryPath).absoluteFilePath(QStringLiteral("current-document.dspx"));
        const auto savedAs =
            registry.invoke(QStringLiteral("documents.save_as"),
                            mergeCommandArguments(runtime.documentVersion(),
                                                  {
                                                      {QStringLiteral("path"),             path},
                                                      {QStringLiteral("overwrite_policy"),
                                                       QStringLiteral("overwrite")             }
        }));
        QVERIFY2(savedAs, qPrintable(savedAs ? QString{} : savedAs.getError().message));
        QCOMPARE(saveCount, savesBeforePathChoice + 1);
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QCOMPARE(fixture.history()->nextUndoEntry(), beforeUndo);
        auto savedDocument = runtime.documents().getDocument(before.documentId);
        QVERIFY(savedDocument);
        QVERIFY(savedDocument.get().saved);

        const auto unchanged = registry.invoke(QStringLiteral("documents.save"),
                                               commandArguments(runtime.documentVersion()));
        QVERIFY2(unchanged, qPrintable(unchanged ? QString{} : unchanged.getError().message));
        QCOMPARE(saveCount, savesBeforePathChoice + 2);

        QFile external(path);
        QVERIFY(external.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(external.write("external"), qint64{8});
        external.close();
        const auto savesBeforeReject = saveCount;
        const auto rejected =
            registry.invoke(QStringLiteral("documents.save"),
                            mergeCommandArguments(runtime.documentVersion(),
                                                  {
                                                      {QStringLiteral("overwrite_policy"),
                                                       QStringLiteral("reject")}
        }));
        QVERIFY(!rejected);
        QCOMPARE(rejected.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
        QCOMPARE(saveCount, savesBeforeReject);
        QFile preserved(path);
        QVERIFY(preserved.open(QIODevice::ReadOnly));
        QCOMPARE(preserved.readAll(), QByteArrayLiteral("external"));
        preserved.close();
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QCOMPARE(fixture.history()->nextUndoEntry(), beforeUndo);

        const auto conflict = registry.invoke(QStringLiteral("documents.save"),
                                              commandArguments(runtime.documentVersion()));
        QVERIFY(!conflict);
        QCOMPARE(conflict.getError().code, Automation::AutomationErrorCode::OverwriteDenied);
        QCOMPARE(conflict.getError().fieldPath, QStringLiteral("overwrite_policy"));
        QCOMPARE(saveCount, savesBeforeReject);
        QVERIFY(preserved.open(QIODevice::ReadOnly));
        QCOMPARE(preserved.readAll(), QByteArrayLiteral("external"));
        preserved.close();

        const auto confirmed =
            registry.invoke(QStringLiteral("documents.save"),
                            mergeCommandArguments(runtime.documentVersion(),
                                                  {
                                                      {QStringLiteral("overwrite_policy"),
                                                       QStringLiteral("overwrite")}
        }));
        QVERIFY2(confirmed, qPrintable(confirmed ? QString{} : confirmed.getError().message));
        QCOMPARE(saveCount, savesBeforeReject + 1);
        QFile overwritten(path);
        QVERIFY(overwritten.open(QIODevice::ReadOnly));
        QCOMPARE(overwritten.readAll(), QByteArrayLiteral("registry-save"));
        overwritten.close();
        QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforeModel);
        QCOMPARE(fixture.history()->nextUndoEntry(), beforeUndo);
        savedDocument = runtime.documents().getDocument(before.documentId);
        QVERIFY(savedDocument);
        QVERIFY(savedDocument.get().saved);

        const auto created = newDocument();
        QVERIFY2(created, qPrintable(created ? QString{} : created.getError().message));
        QVERIFY(runtime.documentVersion().documentId != before.documentId);
        const auto replacement = runtime.project().getProject(runtime.documentVersion().documentId);
        QVERIFY(replacement);
        QVERIFY(replacement.get().tracks.isEmpty());
        QVERIFY(!fixture.history()->canUndo());
        QVERIFY(!fixture.history()->canRedo());
        QCOMPARE(saveCount, savesBeforeReject + 1);
        QVERIFY(overwritten.open(QIODevice::ReadOnly));
        QCOMPARE(overwritten.readAll(), QByteArrayLiteral("registry-save"));
    }

    void verifyProjectInputGuards(Automation::PublicAutomationRegistry &registry,
                                  Automation::AutomationFileGuard &fileGuard,
                                  const QString &directoryPath, ProjectInputTestControl &control,
                                  const Automation::DocumentId &target) {
        const auto projectPath =
            QDir(directoryPath).absoluteFilePath(QStringLiteral("delayed-open.dspx"));
        QFile project(projectPath);
        const bool projectCreated =
            project.open(QIODevice::WriteOnly | QIODevice::Truncate) && project.write("{}") == 2;
        project.close();
        expect(projectCreated, QStringLiteral("delayed open fixture must be created"));

        const auto opened =
            registry.invoke(QStringLiteral("documents.open"),
                            QJsonObject{
                                {QStringLiteral("path"),                projectPath      },
                                {QStringLiteral("current_document_id"), target.toString()},
                                {QStringLiteral("discard_changes"),     false            },
        },
                            {.clientId = QStringLiteral("project-input"),
                             .source = Automation::InvocationSource::PublicJsonRpc});
        expect(!opened && bool(control.revalidateOpen) &&
                   control.invocationSource == Automation::InvocationSource::PublicJsonRpc,
               QStringLiteral("open must retain its revalidator and invocation source"));

        const auto revokedRoot = QDir(directoryPath).absoluteFilePath(QStringLiteral("revoked"));
        expect(QDir().mkpath(revokedRoot) && bool(fileGuard.setConfiguredRoots({revokedRoot})),
               QStringLiteral("access root must be replaceable before delayed open starts"));
        if (control.revalidateOpen) {
            const auto revalidated = control.revalidateOpen();
            expect(
                !revalidated &&
                    revalidated.getError().code ==
                        Automation::AutomationErrorCode::PermissionDenied &&
                    revalidated.getError().fieldPath == QStringLiteral("path"),
                QStringLiteral("delayed open must observe revoked read access without a digest"));
        }
        expect(bool(fileGuard.setConfiguredRoots({directoryPath})),
               QStringLiteral("project input roots must be restored"));

        const auto plannedPath =
            QDir(directoryPath).absoluteFilePath(QStringLiteral("planned-open.mid"));
        const auto plannedBytes =
            QByteArray::fromHex("4d546864000000060000000101e04d54726b0000001b"
                                "00ff03044c65616400ff05026c6100903c408360803c0000ff2f00");
        QFile plannedProject(plannedPath);
        const bool plannedProjectCreated =
            plannedProject.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            plannedProject.write(plannedBytes) == plannedBytes.size();
        plannedProject.close();
        expect(plannedProjectCreated, QStringLiteral("project snapshot fixture must be created"));
        const auto plan = registry.invoke(QStringLiteral("formats.inspect"),
                                          QJsonObject{
                                              {QStringLiteral("path"),    plannedPath           },
                                              {QStringLiteral("purpose"), QStringLiteral("open")},
        });
        reportFailure(QStringLiteral("formats.inspect"), plan);
        expect(bool(plan), QStringLiteral("project snapshot fixture must produce an open plan"));
        if (plan) {
            const auto sources = plan.get().value(QStringLiteral("sources")).toArray();
            QCOMPARE(sources.size(), 1);
            QCOMPARE(sources.first().toObject().value(QStringLiteral("name")).toString(),
                     QStringLiteral("Lead"));
            QCOMPARE(plan.get().value(QStringLiteral("lyrics_preview")).toArray(),
                     QJsonArray{QStringLiteral("la")});
            QVERIFY(!plan.get().value(QStringLiteral("encoding")).toString().isEmpty());
            control.revalidateOpen = {};
            const auto plannedOpen =
                registry.invoke(QStringLiteral("documents.open"),
                                QJsonObject{
                                    {QStringLiteral("path"),                plannedPath      },
                                    {QStringLiteral("current_document_id"), target.toString()},
                                    {QStringLiteral("plan_digest"),
                                     plan.get().value(QStringLiteral("plan_digest"))         },
                                    {QStringLiteral("discard_changes"),     false            },
            });
            expect(!plannedOpen && bool(control.revalidateOpen),
                   QStringLiteral("planned open must retain its input snapshot revalidator"));
            if (control.revalidateOpen) {
                const auto snapshot = control.revalidateOpen();
                expect(snapshot && snapshot.get() && *snapshot.get() == plannedBytes,
                       QStringLiteral("planned open must return the exact verified input bytes"));

                auto replacementBytes = plannedBytes;
                replacementBytes[13] = static_cast<char>(0xdf);
                QFile replacement(plannedPath);
                const bool replaced =
                    replacement.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
                    replacement.write(replacementBytes) == replacementBytes.size();
                replacement.close();
                const auto stale = control.revalidateOpen();
                expect(replaced && !stale &&
                           stale.getError().code ==
                               Automation::AutomationErrorCode::InvalidArgument &&
                           stale.getError().fieldPath == QStringLiteral("plan_digest"),
                       QStringLiteral(
                           "planned open must reject source bytes changed after inspection"));
            }
        }

        const auto oversizedPath =
            QDir(directoryPath).absoluteFilePath(QStringLiteral("oversized.dspx"));
        QFile oversized(oversizedPath);
        const bool oversizedCreated =
            oversized.open(QIODevice::WriteOnly) &&
            oversized.resize(AutomationWire::MaximumFormatInspectionBytes + 1);
        oversized.close();
        expect(oversizedCreated, QStringLiteral("oversized inspection fixture must be created"));
        const auto inspected =
            registry.invoke(QStringLiteral("formats.inspect"),
                            QJsonObject{
                                {QStringLiteral("path"),    oversizedPath         },
                                {QStringLiteral("purpose"), QStringLiteral("open")},
        });
        expect(!inspected &&
                   inspected.getError().code == Automation::AutomationErrorCode::InvalidArgument &&
                   inspected.getError().fieldPath == QStringLiteral("path"),
               QStringLiteral("formats.inspect must reject files above its synchronous limit"));
    }

    std::optional<PublicEditingFixture>
        createPublicEditingFixture(Automation::PublicAutomationRegistry &registry,
                                   Automation::CoreRuntime &runtime) {
        const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
        if (!project)
            return std::nullopt;

        auto trackInput = commandArguments(runtime.documentVersion());
        trackInput.insert(QStringLiteral("index"), project.get().tracks.size());
        trackInput.insert(QStringLiteral("tracks"),
                          QJsonArray{
                              QJsonObject{
                                          {QStringLiteral("client_ref"), QStringLiteral("registry-track")},
                                          {QStringLiteral("name"), QStringLiteral("Registry Track")},
                                          {QStringLiteral("color_index"), 0},
                                          }
        });
        const auto insertedTrack =
            invokeSchemaValid(registry, QStringLiteral("tracks.insert"), trackInput,
                              QStringLiteral("representative public track insertion"));
        const auto trackIds = insertedTrack
                                  ? createdObjectIds(*insertedTrack, QStringLiteral("track"))
                                  : QList<int>{};
        if (trackIds.size() != 1)
            return std::nullopt;

        PublicEditingFixture fixture;
        fixture.trackId = Automation::TrackId(trackIds.first());
        const auto versionBeforeOverflow = runtime.documentVersion();
        auto overflowInput = commandArguments(versionBeforeOverflow);
        overflowInput.insert(QStringLiteral("clips"),
                             QJsonArray{
                                 QJsonObject{
                                             {QStringLiteral("track_id"), fixture.trackId.value()},
                                             {QStringLiteral("start"), std::numeric_limits<int>::max()},
                                             },
        });
        const auto rejectedOverflow =
            registry.invoke(QStringLiteral("clips.insert"), overflowInput);
        expect(!rejectedOverflow &&
                   rejectedOverflow.getError().code ==
                       Automation::AutomationErrorCode::InvalidArgument &&
                   rejectedOverflow.getError().fieldPath == QStringLiteral("clips[0].length") &&
                   runtime.documentVersion() == versionBeforeOverflow,
               QStringLiteral("default clip length must reject an endpoint beyond the tick range"));

        auto clipInput = commandArguments(runtime.documentVersion());
        clipInput.insert(QStringLiteral("clips"),
                         QJsonArray{
                             QJsonObject{
                                         {QStringLiteral("client_ref"), QStringLiteral("scalar-clip")},
                                         {QStringLiteral("track_id"), fixture.trackId.value()},
                                         {QStringLiteral("start"), 0},
                                         },
                             QJsonObject{
                                         {QStringLiteral("client_ref"), QStringLiteral("note-clip")},
                                         {QStringLiteral("track_id"), fixture.trackId.value()},
                                         {QStringLiteral("start"), 2400},
                                         {QStringLiteral("length"), 1920},
                                         {QStringLiteral("name"), QStringLiteral("Notes")},
                                         },
                             QJsonObject{
                                         {QStringLiteral("client_ref"), QStringLiteral("mix-clip")},
                                         {QStringLiteral("track_id"), fixture.trackId.value()},
                                         {QStringLiteral("start"), 4800},
                                         {QStringLiteral("length"), 1920},
                                         {QStringLiteral("name"), QStringLiteral("Mix")},
                                         },
        });
        const auto insertedClips =
            invokeSchemaValid(registry, QStringLiteral("clips.insert"), clipInput,
                              QStringLiteral("representative public clip insertion"));
        const auto clipIds =
            insertedClips ? createdObjectIds(*insertedClips, QStringLiteral("clip")) : QList<int>{};
        if (clipIds.size() != 3)
            return std::nullopt;
        fixture.scalarClipId = Automation::ClipId(clipIds.at(0));
        fixture.noteClipId = Automation::ClipId(clipIds.at(1));
        fixture.mixClipId = Automation::ClipId(clipIds.at(2));

        auto noteInput = commandArguments(runtime.documentVersion());
        noteInput.insert(QStringLiteral("clip_id"), fixture.noteClipId.value());
        noteInput.insert(QStringLiteral("notes"),
                         QJsonArray{
                             QJsonObject{
                                         {QStringLiteral("client_ref"), QStringLiteral("note-a")},
                                         {QStringLiteral("local_start"), 0},
                                         {QStringLiteral("length"), 480},
                                         {QStringLiteral("key_index"), 60},
                                         },
                             QJsonObject{
                                         {QStringLiteral("client_ref"), QStringLiteral("note-b")},
                                         {QStringLiteral("local_start"), 720},
                                         {QStringLiteral("length"), 480},
                                         {QStringLiteral("key_index"), 64},
                                         {QStringLiteral("lyric"), QStringLiteral("seed")},
                                         },
        });
        const auto insertedNotes =
            invokeSchemaValid(registry, QStringLiteral("notes.insert"), noteInput,
                              QStringLiteral("representative public note insertion"));
        const auto noteIds =
            insertedNotes ? createdObjectIds(*insertedNotes, QStringLiteral("note")) : QList<int>{};
        if (noteIds.size() != 2)
            return std::nullopt;
        fixture.noteIds = {Automation::NoteId(noteIds.at(0)), Automation::NoteId(noteIds.at(1))};
        return fixture;
    }

    QJsonObject voiceSelection(const SingerInfo &singer, const SpeakerInfo &speaker) {
        return {
            {QStringLiteral("singer"),
             QJsonObject{
                 {QStringLiteral("package_id"), singer.packageId()},
                 {QStringLiteral("package_version"), singer.packageVersion().toString()},
                 {QStringLiteral("singer_id"), singer.singerId()},
             }                                                                                   },
            {QStringLiteral("speaker"), QJsonObject{{QStringLiteral("speaker_id"), speaker.id()}}},
        };
    }

    bool invokeChangedOnce(Automation::PublicAutomationRegistry &registry,
                           Automation::CoreRuntime &runtime, const QString &operationId,
                           const QJsonObject &operationArguments, const QString &clientId,
                           const QString &label) {
        const auto before = runtime.documentVersion();
        const auto result = registry.invoke(
            operationId, mergeCommandArguments(before, operationArguments), {.clientId = clientId});
        const bool succeeded = result && result.get().value(QStringLiteral("changed")).toBool() &&
                               runtime.documentVersion().revision == before.revision + 1;
        expect(succeeded, label + QStringLiteral(" must succeed as exactly one revision"));
        return succeeded;
    }

    QJsonObject voiceContextSnapshot(Automation::PublicAutomationRegistry &registry,
                                     Automation::CoreRuntime &runtime, const QString &operationId,
                                     const QString &idField, const int id) {
        const auto result = registry.invoke(
            operationId,
            QJsonObject{
                {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()},
                {idField,                       id                                             },
        });
        return result ? result.get()
                            .value(QStringLiteral("snapshot"))
                            .toObject()
                            .value(QStringLiteral("voice_context"))
                            .toObject()
                      : QJsonObject{};
    }

    QJsonObject speakerMixSnapshot(Automation::PublicAutomationRegistry &registry,
                                   Automation::CoreRuntime &runtime, const QString &targetType,
                                   const int targetId) {
        const auto result = registry.invoke(
            QStringLiteral("speaker_mix.get"),
            QJsonObject{
                {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()},
                {QStringLiteral("target"),
                 QJsonObject{
                     {QStringLiteral("type"), targetType},
                     {QStringLiteral("id"), targetId},
                 }                                                                             },
        });
        reportFailure(QStringLiteral("speaker_mix.get"), result);
        return result ? result.get().value(QStringLiteral("snapshot")).toObject() : QJsonObject{};
    }

    void verifyPublicVoiceAndSpeakerMix(
        Automation::PublicAutomationRegistry &registry,
        AutomationTestSupport::TestRuntime &testRuntime, const PublicEditingFixture &fixture,
        const SingerInfo &singer, const SingerInfo &sameIdNewerSinger,
        const SpeakerInfo &sameIdNewerSpeaker, const SpeakerInfo &sameIdNewerSpeakerB,
        const SingerInfo &singleSpeakerSinger, QList<Automation::PackageDto> &catalog) {
        auto &runtime = testRuntime.runtime();
        const auto voices = invokeSchemaValid(registry, QStringLiteral("voices.list"), {},
                                              QStringLiteral("versioned voices.list"));
        QSet<QString> matchingVersions;
        if (voices) {
            for (const auto &value : voices->value(QStringLiteral("singers")).toArray()) {
                const auto candidate = value.toObject();
                if (candidate.value(QStringLiteral("package_id")) == singer.packageId() &&
                    candidate.value(QStringLiteral("singer_id")) == singer.singerId()) {
                    matchingVersions.insert(
                        candidate.value(QStringLiteral("package_version")).toString());
                }
            }
        }
        expect(matchingVersions == QSet<QString>{singer.packageVersion().toString(),
                                                 sameIdNewerSinger.packageVersion().toString()},
               QStringLiteral("voices.list must expose complete references for same-ID versions"));
        QVERIFY(voices);
        const auto expectedVoices = voices->value(QStringLiteral("singers")).toArray();
        const auto beforePaging = runtime.documentVersion();
        const auto beforePagingModel = TestSupport::projectSnapshot(testRuntime.model());
        const auto *beforePagingUndo = testRuntime.history()->nextUndoEntry();
        QString cursor;
        QString firstCursor;
        for (qsizetype index = 0; index < expectedVoices.size(); ++index) {
            QJsonObject arguments{
                {QStringLiteral("limit"), 1}
            };
            if (!cursor.isEmpty())
                arguments.insert(QStringLiteral("cursor"), cursor);
            const auto page = invokeSchemaValid(registry, QStringLiteral("voices.list"), arguments,
                                                QStringLiteral("paged voice catalog"));
            QVERIFY(page);
            QCOMPARE(page->value(QStringLiteral("singers")).toArray(),
                     QJsonArray{expectedVoices.at(index)});
            cursor = page->value(QStringLiteral("next_cursor")).toString();
            QCOMPARE(cursor.isEmpty(), index + 1 == expectedVoices.size());
            if (index == 0)
                firstCursor = cursor;
        }
        QVERIFY(!firstCursor.isEmpty());
        const auto changedScope = registry.invoke(
            QStringLiteral("voices.list"),
            QJsonObject{
                {QStringLiteral("limit"),  1                                             },
                {QStringLiteral("query"),  QStringLiteral("Localized Registry Singer V2")},
                {QStringLiteral("cursor"), firstCursor                                   }
        });
        QVERIFY(!changedScope);
        QCOMPARE(changedScope.getError().code, Automation::AutomationErrorCode::InvalidArgument);
        QCOMPARE(changedScope.getError().fieldPath, QStringLiteral("cursor"));
        QCOMPARE(runtime.documentVersion(), beforePaging);
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforePagingModel);
        QCOMPARE(testRuntime.history()->nextUndoEntry(), beforePagingUndo);
        const auto localizedVoices = invokeSchemaValid(
            registry, QStringLiteral("voices.list"),
            QJsonObject{
                {QStringLiteral("query"), QStringLiteral("Localized Registry Singer V2")}
        },
            QStringLiteral("localized voices.list"));
        const auto localizedVoiceItems =
            localizedVoices ? localizedVoices->value(QStringLiteral("singers")).toArray()
                            : QJsonArray{};
        const auto localizedVoice = localizedVoiceItems.size() == 1
                                        ? localizedVoiceItems.first().toObject()
                                        : QJsonObject{};
        expect(
            localizedVoiceItems.size() == 1 &&
                localizedVoice.value(QStringLiteral("name")) == sameIdNewerSinger.name() &&
                localizedVoice.value(QStringLiteral("display_name")) ==
                    QStringLiteral("Localized Registry Singer V2"),
            QStringLiteral("voices.list must search localized aliases and preserve default names"));

        auto implicitVoice = voiceSelection(singleSpeakerSinger, sameIdNewerSpeaker);
        implicitVoice.remove(QStringLiteral("speaker"));
        QVERIFY(invokeChangedOnce(registry, runtime, QStringLiteral("tracks.set_voice"),
                                  {
                                      {QStringLiteral("track_id"), fixture.trackId.value()},
                                      {QStringLiteral("voice"),    implicitVoice          }
        },
                                  QStringLiteral("single-speaker-default"),
                                  QStringLiteral("a single speaker is selected implicitly")));
        const auto automaticVoice =
            voiceContextSnapshot(registry, runtime, QStringLiteral("tracks.get"),
                                 QStringLiteral("track_id"), fixture.trackId.value());
        QCOMPARE(automaticVoice.value(QStringLiteral("own_voice")).toObject(),
                 voiceSelection(singleSpeakerSinger, sameIdNewerSpeaker));

        {
            const auto originalCatalog = catalog;
            const auto restoreCatalog = qScopeGuard([&] { catalog = originalCatalog; });
            const auto versionBeforeRemoval = runtime.documentVersion();
            const auto modelBeforeRemoval = TestSupport::projectSnapshot(testRuntime.model());
            const auto *undoBeforeRemoval = testRuntime.history()->nextUndoEntry();
            catalog.removeIf([&](const Automation::PackageDto &package) {
                return package.id == singleSpeakerSinger.packageId() &&
                       package.version == singleSpeakerSinger.packageVersion();
            });
            const auto removedVoice = registry.invoke(
                QStringLiteral("voices.describe"),
                {
                    {QStringLiteral("singer"), automaticVoice.value(QStringLiteral("own_voice"))
                                                   .toObject()
                                                   .value(QStringLiteral("singer"))
                                                   .toObject()}
            });
            QVERIFY(!removedVoice);
            QCOMPARE(removedVoice.getError().code, Automation::AutomationErrorCode::NotFound);
            QCOMPARE(removedVoice.getError().fieldPath, QStringLiteral("singer"));
            const auto stalePage = registry.invoke(
                QStringLiteral("voices.list"),
                {
                    {QStringLiteral("limit"),  1          },
                    {QStringLiteral("cursor"), firstCursor}
            });
            QVERIFY(!stalePage);
            QCOMPARE(stalePage.getError().code, Automation::AutomationErrorCode::InvalidArgument);
            QCOMPARE(stalePage.getError().fieldPath, QStringLiteral("cursor"));
            const auto remainingVoice = registry.invoke(
                QStringLiteral("voices.describe"),
                {
                    {QStringLiteral("singer"), voiceSelection(singer, singer.speakers().first())
                                                   .value(QStringLiteral("singer"))
                                                   .toObject()}
            });
            QVERIFY2(remainingVoice,
                     qPrintable(remainingVoice ? QString{} : remainingVoice.getError().message));
            QCOMPARE(remainingVoice.get()
                         .value(QStringLiteral("snapshot"))
                         .toObject()
                         .value(QStringLiteral("package_version"))
                         .toString(),
                     singer.packageVersion().toString());
            QCOMPARE(runtime.documentVersion(), versionBeforeRemoval);
            QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), modelBeforeRemoval);
            QCOMPARE(testRuntime.history()->nextUndoEntry(), undoBeforeRemoval);
            catalog = originalCatalog;
            const auto restoredVoice = registry.invoke(
                QStringLiteral("voices.describe"),
                {
                    {QStringLiteral("singer"), automaticVoice.value(QStringLiteral("own_voice"))
                                                   .toObject()
                                                   .value(QStringLiteral("singer"))
                                                   .toObject()}
            });
            QVERIFY2(restoredVoice,
                     qPrintable(restoredVoice ? QString{} : restoredVoice.getError().message));
            QCOMPARE(restoredVoice.get()
                         .value(QStringLiteral("snapshot"))
                         .toObject()
                         .value(QStringLiteral("singer_id"))
                         .toString(),
                     singleSpeakerSinger.singerId());
            const auto resumedPage = registry.invoke(
                QStringLiteral("voices.list"),
                {
                    {QStringLiteral("limit"),  1          },
                    {QStringLiteral("cursor"), firstCursor}
            });
            QVERIFY2(resumedPage,
                     qPrintable(resumedPage ? QString{} : resumedPage.getError().message));
            QCOMPARE(resumedPage.get().value(QStringLiteral("singers")).toArray(),
                     QJsonArray{expectedVoices.at(1)});
            QCOMPARE(runtime.documentVersion(), versionBeforeRemoval);
            QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), modelBeforeRemoval);
            QCOMPARE(testRuntime.history()->nextUndoEntry(), undoBeforeRemoval);
        }

        const auto exactVoice = voiceSelection(sameIdNewerSinger, sameIdNewerSpeaker);
        auto aliasedVoice = exactVoice;
        auto aliasedSinger = exactVoice.value(QStringLiteral("singer")).toObject();
        aliasedSinger.insert(QStringLiteral("package_version"), QStringLiteral("2.0.0"));
        aliasedVoice.insert(QStringLiteral("singer"), aliasedSinger);
        auto ambiguousVoice = exactVoice;
        ambiguousVoice.remove(QStringLiteral("speaker"));
        const auto beforeAmbiguous = runtime.documentVersion();
        const auto beforeAmbiguousModel = TestSupport::projectSnapshot(testRuntime.model());
        const auto *beforeAmbiguousUndo = testRuntime.history()->nextUndoEntry();
        const auto rejectedVoice = registry.invoke(
            QStringLiteral("tracks.set_voice"),
            {
                {QStringLiteral("document_id"),   beforeAmbiguous.documentId.toString()},
                {QStringLiteral("base_revision"), qint64(beforeAmbiguous.revision)     },
                {QStringLiteral("track_id"),      fixture.trackId.value()              },
                {QStringLiteral("voice"),         ambiguousVoice                       }
        });
        QVERIFY(!rejectedVoice);
        QCOMPARE(rejectedVoice.getError().code, Automation::AutomationErrorCode::InvalidArgument);
        QCOMPARE(rejectedVoice.getError().fieldPath, QStringLiteral("voice.speaker"));
        QCOMPARE(runtime.documentVersion(), beforeAmbiguous);
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeAmbiguousModel);
        QCOMPARE(testRuntime.history()->nextUndoEntry(), beforeAmbiguousUndo);
        const auto described = invokeSchemaValid(registry, QStringLiteral("voices.describe"),
                                                 QJsonObject{
                                                     {QStringLiteral("singer"), aliasedSinger}
        },
                                                 QStringLiteral("versioned voices.describe"));
        const auto describedSnapshot =
            described ? described->value(QStringLiteral("snapshot")).toObject() : QJsonObject{};
        expect(described &&
                   describedSnapshot.value(QStringLiteral("package_version")).toString() ==
                       sameIdNewerSinger.packageVersion().toString() &&
                   describedSnapshot.value(QStringLiteral("name")) == sameIdNewerSinger.name() &&
                   describedSnapshot.value(QStringLiteral("display_name")) ==
                       QStringLiteral("Localized Registry Singer V2") &&
                   describedSnapshot.value(QStringLiteral("localized_names"))
                           .toObject()
                           .value(QStringLiteral("en")) ==
                       QStringLiteral("Localized Registry Singer V2") &&
                   describedSnapshot.value(QStringLiteral("speakers"))
                           .toArray()
                           .first()
                           .toObject()
                           .value(QStringLiteral("speaker_id")) == sameIdNewerSpeaker.id() &&
                   describedSnapshot.value(QStringLiteral("speakers"))
                           .toArray()
                           .first()
                           .toObject()
                           .value(QStringLiteral("display_name")) ==
                       QStringLiteral("Localized Speaker V2") &&
                   describedSnapshot.value(QStringLiteral("speakers"))
                           .toArray()
                           .first()
                           .toObject()
                           .value(QStringLiteral("localized_names"))
                           .toObject()
                           .value(QStringLiteral("en")) == QStringLiteral("Localized Speaker V2") &&
                   describedSnapshot.value(QStringLiteral("languages"))
                           .toArray()
                           .first()
                           .toObject()
                           .value(QStringLiteral("localized_names"))
                           .toObject()
                           .value(QStringLiteral("en")) == QStringLiteral("Localized Japanese"),
               QStringLiteral("voices.describe must resolve the requested package version"));

        {
            // A stored route projection is authoritative: the declared language it
            // omits must not be reported as ready.
            auto projected = singer;
            projected.setConversionLanguages({QStringLiteral("en")});
            const auto originalCatalog = catalog;
            const auto restoreCatalog = qScopeGuard([&] { catalog = originalCatalog; });
            for (auto &package : catalog) {
                if (package.id != projected.packageId() ||
                    package.version != projected.packageVersion())
                    continue;
                for (auto &entry : package.singers) {
                    if (entry.singerId == projected.singerId())
                        entry.info = projected;
                }
            }
            const auto projectedDescription = registry.invoke(
                QStringLiteral("voices.describe"),
                {
                    {QStringLiteral("singer"), voiceSelection(projected, projected.speakers().first())
                                                   .value(QStringLiteral("singer"))
                                                   .toObject()}
            });
            QVERIFY(projectedDescription);
            bool englishReady = false;
            bool chineseReady = true;
            for (const auto &value : projectedDescription.get()
                                         .value(QStringLiteral("snapshot"))
                                         .toObject()
                                         .value(QStringLiteral("languages"))
                                         .toArray()) {
                const auto entry = value.toObject();
                const auto languageId = entry.value(QStringLiteral("language_id")).toString();
                if (languageId == QStringLiteral("en"))
                    englishReady = entry.value(QStringLiteral("g2p_ready")).toBool();
                if (languageId == QStringLiteral("zh"))
                    chineseReady = entry.value(QStringLiteral("g2p_ready")).toBool();
            }
            expect(englishReady && !chineseReady,
                   QStringLiteral("voices.describe must derive readiness from the route "
                                  "projection"));
        }
        invokeChangedOnce(registry, runtime, QStringLiteral("tracks.set_voice"),
                          QJsonObject{
                              {QStringLiteral("track_id"), fixture.trackId.value()},
                              {QStringLiteral("voice"),    aliasedVoice           }
        },
                          QStringLiteral("track-set-versioned-voice"),
                          QStringLiteral("tracks.set_voice with an exact package version"));
        const auto voiceContext =
            voiceContextSnapshot(registry, runtime, QStringLiteral("tracks.get"),
                                 QStringLiteral("track_id"), fixture.trackId.value());
        const auto singerRef = voiceContext.value(QStringLiteral("own_voice"))
                                   .toObject()
                                   .value(QStringLiteral("singer"))
                                   .toObject();
        const auto speakerRef = voiceContext.value(QStringLiteral("own_voice"))
                                    .toObject()
                                    .value(QStringLiteral("speaker"))
                                    .toObject();
        expect(singerRef.value(QStringLiteral("package_version")).toString() ==
                       sameIdNewerSinger.packageVersion().toString() &&
                   speakerRef.value(QStringLiteral("speaker_id")).toString() ==
                       sameIdNewerSpeaker.id(),
               QStringLiteral("track voice selection must distinguish packages by version"));
        const auto singleSources =
            speakerMixSnapshot(registry, runtime, QStringLiteral("track"), fixture.trackId.value())
                .value(QStringLiteral("mix"))
                .toObject()
                .value(QStringLiteral("sources"))
                .toArray();
        QCOMPARE(singleSources.size(), 1);
        QCOMPARE(singleSources.first().toObject().value(QStringLiteral("weight")).toDouble(), 1.0);

        const QJsonObject exactMix{
            {QStringLiteral("singer"),  singerRef},
            {QStringLiteral("sources"),
             QJsonArray{
                 QJsonObject{
                     {QStringLiteral("speaker"),
                      QJsonObject{{QStringLiteral("speaker_id"), sameIdNewerSpeaker.id()}}},
                     {QStringLiteral("weight"), 0.25},
                 },
                 QJsonObject{
                     {QStringLiteral("speaker"),
                      QJsonObject{{QStringLiteral("speaker_id"), sameIdNewerSpeakerB.id()}}},
                     {QStringLiteral("weight"), 0.75},
                 },
             }                                   },
        };
        invokeChangedOnce(registry, runtime, QStringLiteral("speaker_mix.set_fixed"),
                          QJsonObject{
                              {QStringLiteral("target"),
                               QJsonObject{{QStringLiteral("type"), QStringLiteral("track")},
                                           {QStringLiteral("id"), fixture.trackId.value()}}},
                              {QStringLiteral("mix"),    exactMix                          },
        },
                          QStringLiteral("track-set-versioned-mix"),
                          QStringLiteral("speaker_mix.set_fixed with an exact package version"));
        const auto mix =
            speakerMixSnapshot(registry, runtime, QStringLiteral("track"), fixture.trackId.value())
                .value(QStringLiteral("mix"))
                .toObject();
        expect(mix.value(QStringLiteral("singer"))
                           .toObject()
                           .value(QStringLiteral("package_version")) ==
                       sameIdNewerSinger.packageVersion().toString() &&
                   mix.value(QStringLiteral("sources"))
                           .toArray()
                           .first()
                           .toObject()
                           .value(QStringLiteral("speaker"))
                           .toObject()
                           .value(QStringLiteral("speaker_id")) == sameIdNewerSpeaker.id(),
               QStringLiteral("Speaker Mix must preserve the requested package version"));

        const auto context = [&] {
            return Automation::CommandContext{.expected = runtime.documentVersion(),
                                              .source = Automation::InvocationSource::Test};
        };
        Automation::ClipDraftDto followingClip;
        followingClip.clientRef = QStringLiteral("following-voice");
        followingClip.properties.start = 7200;
        followingClip.properties.length = 480;
        followingClip.properties.clipLen = 480;
        const auto inserted =
            runtime.project().insertClips(context(), {
                                                         {fixture.trackId, followingClip}
        });
        QVERIFY(inserted);
        QCOMPARE(inserted.get().createdObjects.size(), 1);
        const auto voiceClipId =
            Automation::ClipId(inserted.get().createdObjects.first().object.value);
        const auto queryClipVoice = [&] {
            const auto before = runtime.documentVersion();
            const auto beforeModel = TestSupport::projectSnapshot(testRuntime.model());
            const auto *undoEntry = testRuntime.history()->nextUndoEntry();
            const auto result =
                registry.invoke(QStringLiteral("clips.get"),
                                {
                                    {QStringLiteral("document_id"), before.documentId.toString()},
                                    {QStringLiteral("clip_id"),     voiceClipId.value()         }
            });
            reportFailure(QStringLiteral("clips.get"), result);
            expect(bool(result), QStringLiteral("clip voice query must resolve the actual clip"));
            expect(runtime.documentVersion() == before &&
                       TestSupport::projectSnapshot(testRuntime.model()) == beforeModel &&
                       testRuntime.history()->nextUndoEntry() == undoEntry,
                   QStringLiteral("clip voice queries must not change the document or history"));
            return result ? result.get()
                                .value(QStringLiteral("snapshot"))
                                .toObject()
                                .value(QStringLiteral("voice_context"))
                                .toObject()
                          : QJsonObject{};
        };
        const auto inherited = queryClipVoice();
        QVERIFY(inherited.value(QStringLiteral("inherits_track")).toBool());
        QVERIFY(inherited.value(QStringLiteral("own_voice")).isNull());
        QVERIFY(inherited.value(QStringLiteral("available")).toBool());
        QCOMPARE(inherited.value(QStringLiteral("effective_voice")).toObject(), exactVoice);

        QVERIFY(invokeChangedOnce(
            registry, runtime, QStringLiteral("notes.insert"),
            {
                {QStringLiteral("clip_id"), voiceClipId.value()            },
                {QStringLiteral("notes"),
                 QJsonArray{QJsonObject{{QStringLiteral("local_start"), 0},
                                        {QStringLiteral("length"), 120},
                                        {QStringLiteral("key_index"), 60}}}}
        },
            QStringLiteral("clip-singer-default-lyric"),
            QStringLiteral("default lyric follows the effective singer language")));
        const auto *voiceClip =
            qobject_cast<SingingClip *>(testRuntime.model().findClipById(voiceClipId.value()));
        QVERIFY(voiceClip);
        QCOMPARE(voiceClip->notes().count(), 1);
        QCOMPARE((*voiceClip->notes().begin())->lyric(), QStringLiteral("ra"));

        const auto independentVoice = voiceSelection(singer, singer.speakers().first());
        QVERIFY(invokeChangedOnce(registry, runtime, QStringLiteral("clips.set_voice"),
                                  {
                                      {QStringLiteral("clip_id"), voiceClipId.value()},
                                      {QStringLiteral("voice"),   independentVoice   }
        },
                                  QStringLiteral("clip-independent-voice"),
                                  QStringLiteral("clip voice override")));
        const auto changedTrackVoice = voiceSelection(singer, singer.speakers().last());
        QVERIFY(invokeChangedOnce(registry, runtime, QStringLiteral("tracks.set_voice"),
                                  {
                                      {QStringLiteral("track_id"), fixture.trackId.value()},
                                      {QStringLiteral("voice"),    changedTrackVoice      }
        },
                                  QStringLiteral("track-voice-after-clip-override"),
                                  QStringLiteral("track voice change")));
        const auto independent = queryClipVoice();
        QVERIFY(!independent.value(QStringLiteral("inherits_track")).toBool());
        QCOMPARE(independent.value(QStringLiteral("own_voice")).toObject(), independentVoice);
        QCOMPARE(independent.value(QStringLiteral("effective_voice")).toObject(), independentVoice);

        QVERIFY(invokeChangedOnce(registry, runtime, QStringLiteral("clips.use_track_voice"),
                                  {
                                      {QStringLiteral("clip_id"), voiceClipId.value()}
        },
                                  QStringLiteral("clip-restores-track-voice"),
                                  QStringLiteral("clip voice inheritance")));
        const auto restored = queryClipVoice();
        QVERIFY(restored.value(QStringLiteral("inherits_track")).toBool());
        QCOMPARE(restored.value(QStringLiteral("effective_voice")).toObject(), changedTrackVoice);

        const auto editMix = [&](const QString &operation, QJsonObject arguments) {
            return invokeChangedOnce(registry, runtime, operation, arguments,
                                     QStringLiteral("dynamic-mix-client"), operation);
        };
        QVERIFY(editMix(QStringLiteral("speaker_mix.set_fixed"),
                        {
                            {QStringLiteral("target"),
                             QJsonObject{{QStringLiteral("type"), QStringLiteral("clip")},
                                         {QStringLiteral("id"), voiceClipId.value()}}},
                            {QStringLiteral("mix"),    exactMix                      },
        }));
        QVERIFY(editMix(QStringLiteral("speaker_mix.enable_dynamic"),
                        {
                            {QStringLiteral("clip_id"), voiceClipId.value()},
        }));
        QVERIFY(editMix(QStringLiteral("speaker_mix.keyframes.insert"),
                        {
                            {QStringLiteral("clip_id"),  voiceClipId.value() },
                            {QStringLiteral("position"), 480                 },
                            {QStringLiteral("weights"),  QJsonArray{0.6, 0.4}},
        }));
        const auto versionBeforeQuery = runtime.documentVersion();
        const auto modelBeforeQuery = TestSupport::projectSnapshot(testRuntime.model());
        const auto *undoBeforeQuery = testRuntime.history()->nextUndoEntry();
        const auto dynamic =
            speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value());
        QVERIFY(dynamic.value(QStringLiteral("dynamic_enabled")).toBool());
        QVERIFY(!dynamic.value(QStringLiteral("bypassed")).toBool());
        const auto keyframes = dynamic.value(QStringLiteral("keyframes")).toArray();
        QCOMPARE(keyframes.size(), 2);
        QCOMPARE(keyframes.first().toObject().value(QStringLiteral("position")).toInt(), 0);
        QCOMPARE(keyframes.first().toObject().value(QStringLiteral("weights")).toArray(),
                 (QJsonArray{0.25, 0.75}));
        QCOMPARE(keyframes.last().toObject().value(QStringLiteral("position")).toInt(), 480);
        QCOMPARE(keyframes.last().toObject().value(QStringLiteral("weights")).toArray(),
                 (QJsonArray{0.6, 0.4}));
        QCOMPARE(runtime.documentVersion(), versionBeforeQuery);
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), modelBeforeQuery);
        QCOMPARE(testRuntime.history()->nextUndoEntry(), undoBeforeQuery);
        const auto keyframeId = keyframes.last().toObject().value(QStringLiteral("keyframe_id"));
        QVERIFY(editMix(QStringLiteral("speaker_mix.keyframes.set_weights"),
                        {
                            {QStringLiteral("clip_id"),     voiceClipId.value() },
                            {QStringLiteral("keyframe_id"), keyframeId          },
                            {QStringLiteral("weights"),     QJsonArray{0.2, 0.8}},
        }));
        const auto reweighted =
            speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value())
                .value(QStringLiteral("keyframes"))
                .toArray();
        QCOMPARE(reweighted.size(), keyframes.size());
        QCOMPARE(reweighted.first(), keyframes.first());
        auto expectedKeyframe = keyframes.last().toObject();
        expectedKeyframe.insert(QStringLiteral("weights"), QJsonArray{0.2, 0.8});
        QCOMPARE(reweighted.last().toObject(), expectedKeyframe);
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value())
                     .value(QStringLiteral("keyframes"))
                     .toArray(),
                 keyframes);
        QVERIFY(editMix(QStringLiteral("speaker_mix.keyframes.move"),
                        {
                            {QStringLiteral("clip_id"), voiceClipId.value()            },
                            {QStringLiteral("moves"),
                             QJsonArray{QJsonObject{{QStringLiteral("keyframe_id"), keyframeId},
                                                    {QStringLiteral("position"), 240}}}},
        }));
        const auto moved =
            speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value())
                .value(QStringLiteral("keyframes"))
                .toArray()
                .last()
                .toObject();
        QCOMPARE(moved.value(QStringLiteral("keyframe_id")), keyframeId);
        QCOMPARE(moved.value(QStringLiteral("position")).toInt(), 240);
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value())
                     .value(QStringLiteral("keyframes"))
                     .toArray(),
                 keyframes);
        QVERIFY(editMix(QStringLiteral("speaker_mix.keyframes.remove"),
                        {
                            {QStringLiteral("clip_id"),      voiceClipId.value()   },
                            {QStringLiteral("keyframe_ids"), QJsonArray{keyframeId}}
        }));
        QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value())
                     .value(QStringLiteral("keyframes"))
                     .toArray(),
                 QJsonArray{keyframes.first()});
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), modelBeforeQuery);
        QVERIFY(editMix(QStringLiteral("speaker_mix.set_dynamic_bypass"),
                        {
                            {QStringLiteral("clip_id"),  voiceClipId.value()},
                            {QStringLiteral("bypassed"), true               },
        }));
        const auto bypassed =
            speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value());
        QVERIFY(bypassed.value(QStringLiteral("bypassed")).toBool());
        QCOMPARE(bypassed.value(QStringLiteral("keyframes")).toArray(), keyframes);
        const auto beforeDisable = TestSupport::projectSnapshot(testRuntime.model());
        const auto trackBeforeDisable =
            speakerMixSnapshot(registry, runtime, QStringLiteral("track"), fixture.trackId.value());
        QVERIFY(editMix(QStringLiteral("speaker_mix.disable_dynamic"),
                        {
                            {QStringLiteral("clip_id"), voiceClipId.value()}
        }));
        const auto disabled =
            speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value());
        QVERIFY(!disabled.value(QStringLiteral("dynamic_enabled")).toBool());
        QVERIFY(!disabled.value(QStringLiteral("bypassed")).toBool());
        QVERIFY(disabled.value(QStringLiteral("keyframes")).toArray().isEmpty());
        QCOMPARE(disabled.value(QStringLiteral("mix")).toObject(), exactMix);
        QCOMPARE(
            speakerMixSnapshot(registry, runtime, QStringLiteral("track"), fixture.trackId.value()),
            trackBeforeDisable);
        const auto afterDisable = TestSupport::projectSnapshot(testRuntime.model());
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeDisable);
        QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value()),
                 bypassed);
        QVERIFY(runtime.history().redo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), afterDisable);
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeDisable);

        auto singleMix = exactMix;
        singleMix.insert(
            QStringLiteral("sources"),
            QJsonArray{
                QJsonObject{
                            {QStringLiteral("speaker"),
                     QJsonObject{{QStringLiteral("speaker_id"), sameIdNewerSpeakerB.id()}}},
                            {QStringLiteral("weight"), 1.0},
                            }
        });
        const QList<QPair<QString, int>> singleTargets{
            {QStringLiteral("clip"),  voiceClipId.value()    },
            {QStringLiteral("track"), fixture.trackId.value()},
        };
        for (const auto &[targetType, targetId] : singleTargets) {
            QVERIFY(editMix(
                QStringLiteral("speaker_mix.set_fixed"),
                {
                    {QStringLiteral("target"), QJsonObject{{QStringLiteral("type"), targetType},
                                                           {QStringLiteral("id"), targetId}}},
                    {QStringLiteral("mix"),    singleMix                                                                                  },
            }));
            const auto selectedSingle = speakerMixSnapshot(registry, runtime, targetType, targetId);
            QCOMPARE(selectedSingle.value(QStringLiteral("mix")).toObject(), singleMix);
            QVERIFY(!selectedSingle.value(QStringLiteral("dynamic_enabled")).toBool());
            QVERIFY(selectedSingle.value(QStringLiteral("keyframes")).toArray().isEmpty());
            QVERIFY(!queryClipVoice().value(QStringLiteral("inherits_track")).toBool());
            if (targetType == QStringLiteral("clip")) {
                QCOMPARE(voiceClip->effectiveVoiceContext().speaker.id(), sameIdNewerSpeakerB.id());
                QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("track"),
                                            fixture.trackId.value()),
                         trackBeforeDisable);
            } else {
                QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"),
                                            voiceClipId.value()),
                         bypassed);
            }
            QVERIFY(runtime.history().undo(context()));
            QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeDisable);
        }

        QVERIFY(editMix(QStringLiteral("clips.clear_voice"),
                        {
                            {QStringLiteral("clip_id"), voiceClipId.value()}
        }));
        const auto clearedClip = queryClipVoice();
        QVERIFY(!clearedClip.value(QStringLiteral("inherits_track")).toBool());
        QVERIFY(clearedClip.value(QStringLiteral("effective_voice")).isNull());
        QCOMPARE(
            speakerMixSnapshot(registry, runtime, QStringLiteral("track"), fixture.trackId.value()),
            trackBeforeDisable);
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeDisable);

        QVERIFY(editMix(QStringLiteral("tracks.clear_voice"),
                        {
                            {QStringLiteral("track_id"), fixture.trackId.value()}
        }));
        const auto clearedTrack =
            voiceContextSnapshot(registry, runtime, QStringLiteral("tracks.get"),
                                 QStringLiteral("track_id"), fixture.trackId.value());
        QVERIFY(clearedTrack.value(QStringLiteral("effective_voice")).isNull());
        QCOMPARE(speakerMixSnapshot(registry, runtime, QStringLiteral("clip"), voiceClipId.value()),
                 bypassed);
        QVERIFY(runtime.history().undo(context()));
        QCOMPARE(TestSupport::projectSnapshot(testRuntime.model()), beforeDisable);
    }

    void verifyHostCapabilityAndNativeJsonRpc(Automation::CoreRuntime &runtime,
                                              const QString &directoryPath) {
        Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
        Automation::AutomationFileGuard fileGuard;
        expect(bool(fileGuard.setConfiguredRoots({directoryPath})),
               QStringLiteral("native JSON-RPC file root must configure"));
        Automation::AdmissionController admission;
        auto invocationSource = Automation::InvocationSource::PublicMcp;
        QString invocationClientId;
        Automation::PublicAutomationHostServices services;
        services.hostMode = QStringLiteral("headless");
        services.windowStatus = [] {
            return QJsonArray{
                QJsonObject{{QStringLiteral("window_id"), QStringLiteral("must-not-be-exposed")}}};
        };
        services.openDocument = [&invocationSource, &invocationClientId](
                                    const Automation::PublicDocumentOpenRequest &request)
            -> Automation::AutomationResult<Automation::TaskAcceptedResult> {
            invocationSource = request.command.source;
            invocationClientId = request.command.clientId;
            Automation::AutomationError error;
            error.code = Automation::AutomationErrorCode::Busy;
            error.message = QStringLiteral("Native source capture stopped the open request");
            return error;
        };
        Automation::PublicAutomationRegistry registry(runtime, access, fileGuard, admission,
                                                      std::move(services));
        Automation::NativeJsonRpcDispatcher native(registry);

        const auto enabled = registry.enabledContracts();
        expect(std::all_of(enabled.cbegin(), enabled.cend(),
                           [](const auto &contract) {
                               return contract.hostAvailability == QStringLiteral("both");
                           }),
               QStringLiteral("headless registry must expose only both-host tools"));

        Automation::McpRequestDispatcher mcp(registry,
                                             {
                                                 .name = QStringLiteral("Headless Contract Test"),
                                                 .version = QStringLiteral("1"),
                                             });
        QSet<QString> listedToolIds;
        qsizetype listedToolCount = 0;
        bool toolsListValid = true;
        QString cursor;
        for (qsizetype page = 0; page <= enabled.size(); ++page) {
            AutomationWire::Mcp::RequestEnvelope request{
                .id = QStringLiteral("headless-tools-%1").arg(page),
                .method = QString::fromLatin1(AutomationWire::Mcp::ToolsListMethod),
                .params = cursor.isEmpty() ? QJsonObject{}
                                           : QJsonObject{{QStringLiteral("cursor"), cursor}},
                .protocolVersion = QString::fromLatin1(AutomationWire::Mcp::ProtocolVersion),
            };
            const auto response = mcp.dispatch(request, QStringLiteral("headless-tools"));
            toolsListValid &= !response.contains(QStringLiteral("error"));
            const auto result = response.value(QStringLiteral("result")).toObject();
            const auto tools = result.value(QStringLiteral("tools")).toArray();
            listedToolCount += tools.size();
            for (const auto &value : tools) {
                const auto tool = value.toObject();
                listedToolIds.insert(tool.value(QStringLiteral("name")).toString());
                const auto metadata = tool.value(QStringLiteral("_meta"))
                                          .toObject()
                                          .value(QStringLiteral("org.openvpi.ds-editor-lite/tool"))
                                          .toObject();
                toolsListValid &=
                    metadata.value(QStringLiteral("host_availability")) == QStringLiteral("both");
            }
            cursor = result.value(QStringLiteral("nextCursor")).toString();
            if (cursor.isEmpty())
                break;
        }
        QSet<QString> expectedHeadlessIds;
        for (const auto &contract : AutomationWire::publicToolContracts()) {
            if (contract.hostAvailability == QStringLiteral("both"))
                expectedHeadlessIds.insert(contract.operationId);
        }
        QSet<QString> enabledIds;
        for (const auto &contract : enabled)
            enabledIds.insert(contract.operationId);
        expect(enabledIds == expectedHeadlessIds && toolsListValid && cursor.isEmpty() &&
                   listedToolCount == listedToolIds.size() && listedToolIds == expectedHeadlessIds,
               QStringLiteral(
                   "headless Registry and MCP discovery must match the eligible contracts"));

        const auto guiOnly = registry.invoke(QStringLiteral("track_panel.set_viewport"), {});
        expect(!guiOnly &&
                   guiOnly.getError().code ==
                       Automation::AutomationErrorCode::HostCapabilityUnavailable &&
                   guiOnly.getError().operationId == QStringLiteral("track_panel.set_viewport"),
               QStringLiteral("headless host gate must reject GUI tools before schema validation"));

        access.update(AutomationWire::ControlLevel::L1);
        const auto deniedBeforeSchema = registry.invoke(QStringLiteral("formats.inspect"), {});
        expect(
            !deniedBeforeSchema && deniedBeforeSchema.getError().code ==
                                       Automation::AutomationErrorCode::PermissionDenied,
            QStringLiteral("control policy must reject supported tools before schema validation"));

        const auto unknown = registry.invoke(QStringLiteral("automation.discover"), {});
        expect(!unknown &&
                   unknown.getError().code == Automation::AutomationErrorCode::ToolUnavailable &&
                   unknown.getError().operationId == QStringLiteral("automation.discover"),
               QStringLiteral("unknown public operations must report tool_unavailable"));

        const auto status = registry.invoke(QStringLiteral("application.get_status"), {});
        expect(status &&
                   status.get().value(QStringLiteral("host_mode")) == QStringLiteral("headless") &&
                   status.get().value(QStringLiteral("documents")).toArray().size() == 1 &&
                   status.get().value(QStringLiteral("windows")).toArray().isEmpty(),
               QStringLiteral("headless status must expose one document and no synthetic window"));

        access.update(AutomationWire::ControlLevel::L3);
        const auto nativeStatus =
            native.dispatch(nativeRequest(QStringLiteral("native-status"),
                                          QStringLiteral("application.get_status")),
                            QStringLiteral("native-client"));
        const auto nativeStatusResult = nativeStatus.value(QStringLiteral("result")).toObject();
        expect(
            nativeStatus.value(QStringLiteral("jsonrpc")) == QStringLiteral("2.0") &&
                nativeStatus.value(QStringLiteral("id")) == QStringLiteral("native-status") &&
                !nativeStatus.contains(QStringLiteral("error")) &&
                nativeStatusResult.value(QStringLiteral("host_mode")) ==
                    QStringLiteral("headless") &&
                nativeStatusResult.value(QStringLiteral("documents")).toArray().size() == 1 &&
                nativeStatusResult.value(QStringLiteral("windows")).toArray().isEmpty() &&
                !nativeStatusResult.contains(QStringLiteral("structuredContent")),
            QStringLiteral("native status must accept omitted params and return the raw result"));

        const QList<QJsonValue> validIds{
            QJsonValue(QStringLiteral("string-id")),
            QJsonValue(0),
            QJsonValue(static_cast<qint64>(9007199254740991LL)),
            QJsonValue(static_cast<qint64>(-9007199254740991LL)),
        };
        for (const auto &id : validIds) {
            const auto response = native.dispatch(
                nativeRequest(id, QStringLiteral("application.get_info"), QJsonObject{}),
                QStringLiteral("valid-id"));
            expect(!response.contains(QStringLiteral("error")) &&
                       response.value(QStringLiteral("id")) == id,
                   QStringLiteral("native JSON-RPC must preserve string and safe integer ids"));
        }

        auto notification =
            nativeRequest(QStringLiteral("removed"), QStringLiteral("application.get_info"));
        notification.remove(QStringLiteral("id"));
        const auto notificationResponse =
            native.dispatch(notification, QStringLiteral("notification"));
        expect(nativeErrorCode(notificationResponse) == -32600 &&
                   notificationResponse.value(QStringLiteral("id")).isNull(),
               QStringLiteral("native JSON-RPC notifications must be Invalid Request"));

        const QList<QJsonValue> invalidIds{
            QJsonValue(QJsonValue::Null),
            QJsonValue(true),
            QJsonValue(1.5),
            QJsonValue(static_cast<qint64>(9007199254740992LL)),
            QJsonValue(static_cast<qint64>(-9007199254740992LL)),
            QJsonObject{},
            QJsonArray{},
        };
        for (const auto &id : invalidIds) {
            const auto response =
                native.dispatch(nativeRequest(id, QStringLiteral("application.get_info")),
                                QStringLiteral("invalid-id"));
            expect(nativeErrorCode(response) == -32600 &&
                       response.value(QStringLiteral("id")).isNull(),
                   QStringLiteral("invalid native JSON-RPC ids must produce Invalid Request"));
        }

        const QList<QJsonValue> nonObjectRequests{
            QJsonValue(QJsonValue::Null),
            QJsonValue(QStringLiteral("request")),
            QJsonArray{nativeRequest(1, QStringLiteral("application.get_info"))},
        };
        for (const auto &request : nonObjectRequests) {
            const auto response = native.dispatch(request, QStringLiteral("non-object"));
            expect(nativeErrorCode(response) == -32600 &&
                       response.value(QStringLiteral("id")).isNull(),
                   QStringLiteral("non-object and Batch native requests must be Invalid Request"));
        }
        expect(nativeErrorCode(Automation::NativeJsonRpcDispatcher::parseError()) == -32700,
               QStringLiteral("native malformed JSON must use the standard Parse error"));

        auto missingVersion = nativeRequest(QStringLiteral("missing-version"),
                                            QStringLiteral("application.get_info"));
        missingVersion.remove(QStringLiteral("jsonrpc"));
        auto wrongVersion =
            nativeRequest(QStringLiteral("wrong-version"), QStringLiteral("application.get_info"));
        wrongVersion.insert(QStringLiteral("jsonrpc"), QStringLiteral("1.0"));
        auto unexpectedField = nativeRequest(QStringLiteral("unexpected-field"),
                                             QStringLiteral("application.get_info"));
        unexpectedField.insert(QStringLiteral("extra"), true);
        for (const auto &request : {missingVersion, wrongVersion, unexpectedField}) {
            const auto response = native.dispatch(request, QStringLiteral("invalid-envelope"));
            expect(nativeErrorCode(response) == -32600 &&
                       response.value(QStringLiteral("id")) == request.value(QStringLiteral("id")),
                   QStringLiteral("invalid native envelope fields must produce Invalid Request"));
        }

        for (const auto &method :
             {QJsonValue(QJsonValue::Null), QJsonValue(42), QJsonValue(QString{})}) {
            auto request = nativeRequest(QStringLiteral("invalid-method"),
                                         QStringLiteral("application.get_info"));
            request.insert(QStringLiteral("method"), method);
            const auto response = native.dispatch(request, QStringLiteral("invalid-method"));
            expect(nativeErrorCode(response) == -32600 &&
                       response.value(QStringLiteral("id")) == QStringLiteral("invalid-method"),
                   QStringLiteral("native method must be a non-empty string"));
        }

        for (const auto &method :
             {QStringLiteral("automation.discover"), QStringLiteral("unknown.operation")}) {
            const auto response = native.dispatch(nativeRequest(QStringLiteral("unknown"), method),
                                                  QStringLiteral("unknown-method"));
            expect(nativeErrorCode(response) == -32601 &&
                       nativeErrorData(response).value(QStringLiteral("method")) == method,
                   QStringLiteral("native unknown methods must use Method not found"));
        }

        for (const auto &params :
             {QJsonValue(QJsonValue::Null), QJsonValue(QStringLiteral("params")),
              QJsonValue(QJsonArray{})}) {
            const auto response =
                native.dispatch(nativeRequest(QStringLiteral("invalid-params"),
                                              QStringLiteral("application.get_info"), params),
                                QStringLiteral("invalid-params"));
            expect(nativeErrorCode(response) == -32602 &&
                       nativeErrorData(response).value(QStringLiteral("field_path")) ==
                           QStringLiteral("params"),
                   QStringLiteral("non-object native params must use Invalid params with data"));
        }

        const auto schemaError = native.dispatch(
            nativeRequest(QStringLiteral("schema"), QStringLiteral("formats.inspect"),
                          QJsonObject{
                              {QStringLiteral("path"),    42                    },
                              {QStringLiteral("purpose"), QStringLiteral("open")},
        }),
            QStringLiteral("schema"));
        const auto schemaData = nativeErrorData(schemaError);
        expect(nativeErrorCode(schemaError) == -32602 &&
                   schemaData.value(QStringLiteral("code")) == QStringLiteral("invalid_argument") &&
                   schemaData.value(QStringLiteral("operation_id")) ==
                       QStringLiteral("formats.inspect") &&
                   schemaData.value(QStringLiteral("field_path")) == QStringLiteral("/path"),
               QStringLiteral("native schema failures must include stable automation error data"));

        access.update(AutomationWire::ControlLevel::L1);
        const auto guiHostError = native.dispatch(
            nativeRequest(QStringLiteral("gui-host"), QStringLiteral("track_panel.set_viewport"),
                          QJsonObject{}),
            QStringLiteral("gui-host"));
        const auto guiHostData = nativeErrorData(guiHostError);
        expect(
            nativeErrorCode(guiHostError) == -32000 &&
                guiHostData.value(QStringLiteral("code")) ==
                    QStringLiteral("host_capability_unavailable") &&
                guiHostData.value(QStringLiteral("operation_id")) ==
                    QStringLiteral("track_panel.set_viewport") &&
                !guiHostData.contains(QStringLiteral("field_path")),
            QStringLiteral("native headless Host gate must run before window schema validation"));

        const auto permissionError = native.dispatch(
            nativeRequest(QStringLiteral("permission"), QStringLiteral("formats.list")),
            QStringLiteral("permission"));
        expect(nativeErrorCode(permissionError) == -32000 &&
                   nativeErrorData(permissionError).value(QStringLiteral("code")) ==
                       QStringLiteral("permission_denied"),
               QStringLiteral("native policy failures must preserve permission_denied"));

        const auto businessError = native.dispatch(
            nativeRequest(QStringLiteral("business"), QStringLiteral("documents.get"),
                          QJsonObject{
                              {QStringLiteral("document_id"),
                               QStringLiteral("00000000-0000-4000-8000-000000000099")}
        }),
            QStringLiteral("business"));
        expect(nativeErrorCode(businessError) == -32000 &&
                   nativeErrorData(businessError).value(QStringLiteral("code")) ==
                       QStringLiteral("document_changed"),
               QStringLiteral("native business failures must preserve AutomationError data"));

        access.update(AutomationWire::ControlLevel::L3);
        const auto openPath =
            QDir(directoryPath).absoluteFilePath(QStringLiteral("native-source.dspx"));
        QFile openFile(openPath);
        const auto openFileCreated =
            openFile.open(QIODevice::WriteOnly | QIODevice::Truncate) && openFile.write("{}") == 2;
        openFile.close();
        const auto sourceError = native.dispatch(
            nativeRequest(QStringLiteral("source"), QStringLiteral("documents.open"),
                          QJsonObject{
                              {QStringLiteral("current_document_id"),
                               runtime.documentVersion().documentId.toString()},
                              {QStringLiteral("path"),                openPath},
                              {QStringLiteral("discard_changes"),     false   },
        }),
            QStringLiteral("native-source"));
        expect(openFileCreated && nativeErrorCode(sourceError) == -32000 &&
                   nativeErrorData(sourceError).value(QStringLiteral("code")) ==
                       QStringLiteral("busy") &&
                   invocationSource == Automation::InvocationSource::PublicJsonRpc &&
                   invocationClientId == QStringLiteral("native-source"),
               QStringLiteral("native commands must propagate PublicJsonRpc source and client id"));
    }
}

void AutomationProtocolTests::routing_data() {
    QTest::addColumn<QString>("scenario");
    QTest::newRow("audioPathRouting") << QStringLiteral("audioPathRouting");
    QTest::newRow("projectInputGuards") << QStringLiteral("projectInputGuards");
    QTest::newRow("midiPublicationGate") << QStringLiteral("midiPublicationGate");
    QTest::newRow("midiPreviewSelection") << QStringLiteral("midiPreviewSelection");
    QTest::newRow("savePolicy") << QStringLiteral("savePolicy");
    QTest::newRow("advancedApplication") << QStringLiteral("advancedApplication");
    QTest::newRow("packageRefreshLifetime") << QStringLiteral("packageRefreshLifetime");
    QTest::newRow("applicationLifecycle") << QStringLiteral("applicationLifecycle");
    QTest::newRow("bindingAndPolicy") << QStringLiteral("bindingAndPolicy");
    QTest::newRow("voiceAndSpeakerMix") << QStringLiteral("voiceAndSpeakerMix");
    QTest::newRow("guiBindings") << QStringLiteral("guiBindings");
    QTest::newRow("boundedQueries") << QStringLiteral("boundedQueries");
    QTest::newRow("headlessAndNative") << QStringLiteral("headlessAndNative");
}

void AutomationProtocolTests::routing() {
    QFETCH(QString, scenario);
    UiLanguageManager uiLanguageManager;
    auto registrySpeakerA = SpeakerInfo(QStringLiteral("speaker-a"), QStringLiteral("Speaker A"));
    auto registrySpeakerB = SpeakerInfo(QStringLiteral("speaker-b"), QStringLiteral("Speaker B"));
    auto registrySpeakerV2 =
        SpeakerInfo(QStringLiteral("speaker-v2"), QStringLiteral("Speaker V2"));
    auto registrySpeakerV2B =
        SpeakerInfo(QStringLiteral("speaker-v2-b"), QStringLiteral("Speaker V2 B"));
    registrySpeakerA.setMixable(true);
    registrySpeakerB.setMixable(true);
    registrySpeakerV2.setMixable(true);
    registrySpeakerV2B.setMixable(true);
    registrySpeakerA.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized Speaker A")}
    });
    registrySpeakerV2.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized Speaker V2")}
    });
    auto registryLanguageEn = LanguageInfo(QStringLiteral("en"), QStringLiteral("English"),
                                           QStringLiteral("registry-g2p"));
    registryLanguageEn.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized English")}
    });
    auto registryLanguageZh = LanguageInfo(QStringLiteral("zh"), QStringLiteral("Chinese"),
                                           QStringLiteral("registry-g2p"));
    auto registryLanguageJa = LanguageInfo(QStringLiteral("ja"), QStringLiteral("Japanese"),
                                           QStringLiteral("registry-g2p"));
    registryLanguageJa.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized Japanese")}
    });
    auto registrySinger =
        SingerInfo({QStringLiteral("registry-singer"), QStringLiteral("registry-package"),
                    QVersionNumber(1, 0)},
                   QStringLiteral("Registry Singer"), {registrySpeakerA, registrySpeakerB},
                   {registryLanguageEn, registryLanguageZh}, QStringLiteral("en"));
    registrySinger.setResolutionState(ResolutionState::Resolved);
    registrySinger.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized Registry Singer")}
    });
    auto registrySingerV2 =
        SingerInfo({QStringLiteral("registry-singer"), QStringLiteral("registry-package"),
                    QVersionNumber(2, 0)},
                   QStringLiteral("Registry Singer V2"), {registrySpeakerV2, registrySpeakerV2B},
                   {registryLanguageJa}, QStringLiteral("ja"));
    registrySingerV2.setResolutionState(ResolutionState::Resolved);
    registrySingerV2.setLocalizedNames({
        {QStringLiteral("en"), QStringLiteral("Localized Registry Singer V2")}
    });
    QTemporaryDir privatePackageDirectory;
    expect(privatePackageDirectory.isValid(),
           QStringLiteral("private package fixture directory must be available"));
    Automation::PackageDto registryPackage;
    registryPackage.id = QStringLiteral("registry-package");
    registryPackage.version = QVersionNumber(1, 0);
    registryPackage.vendor = QStringLiteral("Registry Vendor");
    registryPackage.localizedVendor = {
        {QStringLiteral("en"), QStringLiteral("Localized Registry Vendor")}
    };
    registryPackage.description = QStringLiteral("Registry Description");
    registryPackage.localizedDescription = {
        {QStringLiteral("en"), QStringLiteral("Localized Registry Description")}
    };
    registryPackage.license = QStringLiteral("Registry License");
    registryPackage.localizedLicense = {
        {QStringLiteral("en"), QStringLiteral("Localized Registry License")}
    };
    registryPackage.path = privatePackageDirectory.path();
    registryPackage.singers.append({
        .singerId = QStringLiteral("registry-singer"),
        .packageId = registryPackage.id,
        .packageVersion = registryPackage.version,
        .name = QStringLiteral("Registry Singer"),
        .info = registrySinger,
    });
    Automation::PackageDto registryPackageV2;
    registryPackageV2.id = QStringLiteral("registry-package");
    registryPackageV2.version = QVersionNumber(2, 0);
    registryPackageV2.vendor = QStringLiteral("Registry Vendor");
    registryPackageV2.localizedVendor = registryPackage.localizedVendor;
    registryPackageV2.path = privatePackageDirectory.path();
    registryPackageV2.singers.append({
        .singerId = QStringLiteral("registry-singer"),
        .packageId = registryPackageV2.id,
        .packageVersion = registryPackageV2.version,
        .name = QStringLiteral("Registry Singer V2"),
        .info = registrySingerV2,
    });
    const SingerInfo singleSpeakerSinger(
        {QStringLiteral("single-speaker-singer"), registryPackageV2.id, registryPackageV2.version},
        QStringLiteral("Single Speaker Singer"), {registrySpeakerV2}, {registryLanguageJa},
        QStringLiteral("ja"));
    if (scenario == QStringLiteral("voiceAndSpeakerMix")) {
        registryPackageV2.singers.append({
            .singerId = singleSpeakerSinger.singerId(),
            .packageId = registryPackageV2.id,
            .packageVersion = registryPackageV2.version,
            .name = singleSpeakerSinger.name(),
            .info = singleSpeakerSinger,
        });
    }
    Automation::PackageRuntimeServices packageServices;
    const auto packageCatalog = std::make_shared<QList<Automation::PackageDto>>(
        QList<Automation::PackageDto>{registryPackage, registryPackageV2});
    packageServices.installedPackages = [packageCatalog] { return *packageCatalog; };
    auto packageRefreshControl = std::make_shared<PackageRefreshTestControl>();
    packageRefreshControl->privatePath = privatePackageDirectory.path();
    packageServices.refreshPackages =
        [packageRefreshControl](Automation::PackageRefreshCommitGate commitGate,
                                Automation::PackageRefreshCompletion completion) {
            ++packageRefreshControl->starts;
            if (packageRefreshControl->deferNext) {
                packageRefreshControl->deferNext = false;
                packageRefreshControl->pendingCommitGate = std::move(commitGate);
                packageRefreshControl->pendingCompletion = std::move(completion);
                return Automation::AutomationResult<Automation::AutomationUnit>(
                    Automation::AutomationUnit{});
            }
            if (packageRefreshControl->failNext) {
                packageRefreshControl->failNext = false;
                Automation::AutomationError error;
                error.code = Automation::AutomationErrorCode::IoError;
                error.message =
                    QStringLiteral("Unable to scan %1").arg(packageRefreshControl->privatePath);
                completion(std::move(error));
                return Automation::AutomationResult<Automation::AutomationUnit>(
                    Automation::AutomationUnit{});
            }
            if (commitGate && !commitGate()) {
                return Automation::AutomationResult<Automation::AutomationUnit>(
                    Automation::AutomationUnit{});
            }
            completion(Automation::PackageRefreshResultDto{
                .packages = 1,
                .added = {QStringLiteral("registry-package")},
                .failures = {{packageRefreshControl->privatePath,
                              QStringLiteral("Unable to inspect %1/manifest.json")
                                  .arg(packageRefreshControl->privatePath)}},
            });
            return Automation::AutomationResult<Automation::AutomationUnit>(
                Automation::AutomationUnit{});
        };
    Automation::ApplicationRuntimeServices applicationServices;
    applicationServices.info = [] {
        return Automation::ApplicationInfoDto{
            .name = QStringLiteral("DS Editor Lite"),
            .version = QStringLiteral("registry-version"),
            .platform = QStringLiteral("registry-platform"),
            .buildId = QStringLiteral("registry-build-id"),
        };
    };
    auto terminationResult = std::make_shared<Automation::ApplicationTerminationRequestResult>(
        Automation::ApplicationTerminationRequestResult::Accepted);
    auto terminationCalls = std::make_shared<int>(0);
    auto lastTerminationMode = std::make_shared<Automation::ApplicationTerminationMode>(
        Automation::ApplicationTerminationMode::Exit);
    auto lastTerminationSavePolicy = std::make_shared<Automation::ApplicationTerminationSavePolicy>(
        Automation::ApplicationTerminationSavePolicy::Prompt);
    applicationServices.requestTermination =
        [terminationResult, terminationCalls, lastTerminationMode,
         lastTerminationSavePolicy](const Automation::ApplicationTerminationMode mode,
                                    const Automation::ApplicationTerminationSavePolicy savePolicy) {
            ++*terminationCalls;
            *lastTerminationMode = mode;
            *lastTerminationSavePolicy = savePolicy;
            return *terminationResult;
        };
    auto settingsSnapshot = std::make_shared<Automation::SettingsSnapshotDto>();
    settingsSnapshot->general.uiLanguage = QStringLiteral("en_US");
    settingsSnapshot->general.defaultSingingLanguage = QStringLiteral("unknown");
    settingsSnapshot->general.defaultLyrics.insert(QStringLiteral("en"), QStringLiteral("la"));
    if (scenario == QStringLiteral("voiceAndSpeakerMix"))
        settingsSnapshot->general.defaultLyrics.insert(QStringLiteral("ja"), QStringLiteral("ra"));
    settingsSnapshot->appearance.themeId = QStringLiteral("lite");
    settingsSnapshot->appearance.themeMode = QStringLiteral("system");
    settingsSnapshot->audio.driverName = QStringLiteral("test-driver");
    settingsSnapshot->audio.deviceName = QStringLiteral("test-device");
    settingsSnapshot->audio.adoptedBufferSize = 512;
    settingsSnapshot->audio.adoptedSampleRate = 44100.0;
    settingsSnapshot->inference.executionProvider = QStringLiteral("CPU");
    const QDir temporaryDirectory(QDir::tempPath());
    settingsSnapshot->general.recentProjectFiles = {
        temporaryDirectory.filePath(QStringLiteral("registry-recent-a.dspx")),
        temporaryDirectory.filePath(QStringLiteral("registry-recent-b.dspx")),
    };
    Automation::SettingsRuntimeServices settingsServices;
    settingsServices.snapshot = [settingsSnapshot] { return *settingsSnapshot; };
    settingsServices.publicSnapshot = [settingsSnapshot] {
        Automation::PublicSettingsSnapshotDto result;
        result.uiLanguage = Automation::UiLanguagePublicSettingsDto{
            .configured = settingsSnapshot->general.uiLanguage,
            .effective = settingsSnapshot->general.uiLanguage,
            .candidates =
                {
                             {QStringLiteral("en_US"), QStringLiteral("English"), true, {}},
                             {QStringLiteral("zh_CN"), QStringLiteral("简体中文"), true, {}},
                             },
        };
        result.singing = Automation::SingingPublicSettingsDto{
            .configuredDefaultLanguage = settingsSnapshot->general.defaultSingingLanguage,
            .effectiveDefaultLanguage = settingsSnapshot->general.defaultSingingLanguage,
            .configuredDefaultLyrics = settingsSnapshot->general.defaultLyrics,
            .effectiveDefaultLyrics = settingsSnapshot->general.defaultLyrics,
            .languageCandidates =
                {
                                     {QStringLiteral("unknown"), QStringLiteral("Unknown"), true, {}},
                                     {QStringLiteral("en"), QStringLiteral("English"), true, {}},
                                     {QStringLiteral("zh"), QStringLiteral("Chinese"), true, {}},
                                     },
        };
        result.theme = Automation::ThemePublicSettingsDto{
            .configuredThemeId = settingsSnapshot->appearance.themeId,
            .configuredThemeMode = settingsSnapshot->appearance.themeMode,
            .effectiveThemeId = settingsSnapshot->appearance.themeId,
            .effectiveVariantId = QStringLiteral("dark"),
            .effectiveColorType = QStringLiteral("dark"),
            .candidates =
                {
                             {QStringLiteral("lite"), QStringLiteral("Lite"), true, {}},
                             {QStringLiteral("neutral"), QStringLiteral("Neutral"), true, {}},
                             },
        };
        Automation::AudioDevicePublicSettingsDto audio;
        audio.configured = {
            .driverName = settingsSnapshot->audio.driverName,
            .deviceName = settingsSnapshot->audio.deviceName,
            .bufferSize = settingsSnapshot->audio.adoptedBufferSize,
            .sampleRate = settingsSnapshot->audio.adoptedSampleRate,
            .hotPlugNotificationMode = settingsSnapshot->audio.hotPlugNotificationMode,
            .gain = settingsSnapshot->audio.deviceGain,
            .pan = settingsSnapshot->audio.devicePan,
        };
        audio.effective = audio.configured;
        audio.drivers = {
            {
             .id = QStringLiteral("test-driver"),
             .displayName = QStringLiteral("Test Driver"),
             .devices =
                    {
                        {
                            .id = {},
                            .displayName = QStringLiteral("Default Device"),
                        },
                        {
                            .id = QStringLiteral("test-device"),
                            .displayName = QStringLiteral("Test Device"),
                            .bufferSizes = {256, 512},
                            .sampleRates = {44100.0, 48000.0},
                        },
                    }, }
        };
        result.audioDevice = audio;
        result.playbackBehavior = Automation::PlaybackBehaviorPublicSettingsDto{
            .configured = settingsSnapshot->audio.playheadBehavior,
            .effective = settingsSnapshot->audio.playheadBehavior,
            .candidates = {0, 1, 2},
        };
        result.computeDevice = Automation::ComputeDevicePublicSettingsDto{
            .configured = {settingsSnapshot->inference.executionProvider,
                           settingsSnapshot->inference.selectedGpuIndex,
                           settingsSnapshot->inference.selectedGpuId},
            .effective = {settingsSnapshot->inference.executionProvider,
                           settingsSnapshot->inference.selectedGpuIndex,
                           settingsSnapshot->inference.selectedGpuId},
            .providerCandidates =
                {
                           {QStringLiteral("CPU"), QStringLiteral("CPU"), true, {}},
                           {QStringLiteral("DML"), QStringLiteral("DirectML"), true, {}},
                           },
            .gpuCandidates = {{0, QStringLiteral("gpu-0"), QStringLiteral("GPU 0"), true, {}}},
        };
        const Automation::RenderPublicValueDto renderValue{
            settingsSnapshot->inference.samplingSteps,
            settingsSnapshot->inference.depth,
            settingsSnapshot->inference.runVocoderOnCpu,
            settingsSnapshot->inference.autoStartInference,
            settingsSnapshot->inference.playbackLookaheadSeconds,
            settingsSnapshot->inference.pitchSmoothKernelSize,
        };
        result.render = Automation::RenderPublicSettingsDto{
            .configured = renderValue,
            .effective = renderValue,
            .samplingStepsRange = {1,   100,   1   },
            .depthRange = {0.0, 1.0,   0.01},
            .playbackLookaheadRange = {1.0, 120.0, 1.0 },
            .pitchSmoothKernelRange = {0,   21,    2   },
        };
        const Automation::SingerSessionRetentionPublicValueDto retentionValue{
            settingsSnapshot->inference.singerSessionCacheCapacity,
            settingsSnapshot->inference.singerSessionIdleTimeoutSeconds,
        };
        result.singerSessionRetention = Automation::SingerSessionRetentionPublicSettingsDto{
            .configured = retentionValue,
            .effective = retentionValue,
            .capacityCandidates = {1,  4,  8  },
            .idleTimeoutCandidates = {30, 60, 120},
        };
        result.packageSearchPaths = Automation::PackageSearchPathsPublicSettingsDto{
            .configured = settingsSnapshot->general.packageSearchPaths,
            .effective = settingsSnapshot->general.packageSearchPaths,
        };
        return result;
    };
    settingsServices.applyGeneral =
        [settingsSnapshot](const Automation::GeneralSettingsDto &value) {
            settingsSnapshot->general = value;
            return true;
        };
    settingsServices.applyAppearance =
        [settingsSnapshot](const Automation::AppearanceSettingsDto &value) {
            settingsSnapshot->appearance = value;
            return true;
        };
    settingsServices.applyInference =
        [settingsSnapshot](const Automation::InferenceSettingsDto &value) {
            settingsSnapshot->inference = value;
            return true;
        };
    settingsServices.applyAudio = [settingsSnapshot](const Automation::AudioSettingsDto &value) {
        settingsSnapshot->audio = value;
        return true;
    };
    settingsServices.applyUiLanguage =
        [settingsSnapshot](const Automation::GeneralSettingsDto &value) {
            settingsSnapshot->general = value;
            return Automation::AutomationResult<Automation::AutomationUnit>(
                Automation::AutomationUnit{});
        };
    settingsServices.applyTheme =
        [settingsSnapshot](const Automation::AppearanceSettingsDto &value) {
            settingsSnapshot->appearance = value;
            return Automation::AutomationResult<Automation::AutomationUnit>(
                Automation::AutomationUnit{});
        };
    settingsServices.applyAudioDevice =
        [settingsSnapshot](const Automation::AudioSettingsDto &value,
                           const Automation::AudioDeviceSettingsPatchDto &) {
            settingsSnapshot->audio = value;
            return Automation::AutomationResult<Automation::AutomationUnit>(
                Automation::AutomationUnit{});
        };
    settingsServices.applyFillLyric =
        [settingsSnapshot](const Automation::FillLyricSettingsDto &value) {
            settingsSnapshot->fillLyric = value;
            return true;
        };
    const auto builtinLyricRuleId = QStringLiteral("builtin-splitter-1234567890abcdef12345678");
    const auto customLyricRuleId = QStringLiteral("11111111-1111-4111-8111-111111111111");
    settingsSnapshot->fillLyric.builtinSplitterEnabled.insert(QStringLiteral("Character"), true);
    settingsSnapshot->fillLyric.customSplitterRules.append({
        .ruleId = customLyricRuleId,
        .name = QStringLiteral("Registry Custom"),
        .regexes = {QStringLiteral("\\s+")},
        .enabled = true,
        .order = 1,
    });
    settingsSnapshot->fillLyric.splitterOrder = {QStringLiteral("Character"),
                                                 QStringLiteral("Registry Custom")};
    auto lyricRules =
        std::make_shared<QList<Automation::LyricRuleDto>>(QList<Automation::LyricRuleDto>{
            Automation::LyricRuleDto{
                                     .ruleId = builtinLyricRuleId,
                                     .kind = Automation::LyricRuleKind::Splitter,
                                     .builtin = true,
                                     .name = QStringLiteral("Character"),
                                     .regexes = {QStringLiteral(".")},
                                     .enabled = true,
                                     .order = 0,
                                     .engineOrderKey = QStringLiteral("Character"),
                                     },
            Automation::LyricRuleDto{
                                     .ruleId = customLyricRuleId,
                                     .kind = Automation::LyricRuleKind::Splitter,
                                     .builtin = false,
                                     .name = QStringLiteral("Registry Custom"),
                                     .regexes = {QStringLiteral("\\s+")},
                                     .enabled = true,
                                     .order = 1,
                                     .engineOrderKey = QStringLiteral("Registry Custom"),
                                     },
    });
    settingsServices.lyricRules = [lyricRules] { return *lyricRules; };
    settingsServices.testLyricRules = [](const QString &text) {
        return Automation::AutomationResult<Automation::LyricRuleTestResultDto>(
            Automation::LyricRuleTestResultDto{
                .splitTokens = {text},
                .taggedTokens = {{text, QStringLiteral("en"), QStringLiteral("word"), false}},
            });
    };
    auto editorViewState = std::make_shared<EditorViewState>();
    auto editorStableState = std::make_shared<Automation::EditorStableState>();
    Automation::EditorRuntimeServices editorServices;
    editorServices.captureView = [editorViewState] {
        return std::optional<EditorViewState>(*editorViewState);
    };
    editorServices.captureStableState = [editorStableState] { return *editorStableState; };
    editorServices.restoreView = [editorViewState](const EditorViewState &state) {
        *editorViewState = state;
        return true;
    };
    editorServices.setTrackPanelViewport = [editorViewState](const TrackPanelViewState &state) {
        editorViewState->trackPanel = state;
        return true;
    };
    editorServices.setPanelVisibility = [editorViewState](const bool trackVisible,
                                                          const bool clipVisible) {
        if (!trackVisible && !clipVisible)
            return false;
        editorViewState->layout.trackPanelVisible = trackVisible;
        editorViewState->layout.bottomPanelVisible = clipVisible;
        return true;
    };
    const auto showRegion = [editorViewState](const EditorViewGlobal::Region region) {
        if (region == EditorViewGlobal::Region::TrackPanel) {
            editorViewState->layout.trackPanelVisible = true;
        } else if (region == EditorViewGlobal::Region::PianoRoll ||
                   region == EditorViewGlobal::Region::Parameters) {
            editorViewState->layout.bottomPanelVisible = true;
            editorViewState->layout.bottomPanelPageId = QStringLiteral("ClipEditor");
            if (region == EditorViewGlobal::Region::PianoRoll)
                editorViewState->layout.pianoRollVisible = true;
            else
                editorViewState->layout.parametersVisible = true;
        } else {
            return false;
        }
        editorViewState->layout.activeRegion = region;
        return true;
    };
    editorServices.showRegion = showRegion;
    editorServices.focusRegion = [](const EditorViewGlobal::Region) { return false; };
    editorServices.setClipEditorTimeViewport = [editorViewState](const double centerTick,
                                                                 const double horizontalScale) {
        editorViewState->pianoRoll.centerTick = centerTick;
        editorViewState->pianoRoll.horizontalScale = horizontalScale;
        return true;
    };
    editorServices.setPianoRollPitchViewport = [editorViewState](const double centerKeyIndex,
                                                                 const double verticalScale) {
        editorViewState->pianoRoll.centerKeyIndex = centerKeyIndex;
        editorViewState->pianoRoll.verticalScale = verticalScale;
        return true;
    };
    editorServices.setPianoRollEditMode =
        [editorViewState](const EditorViewGlobal::PianoRollEditMode mode) {
            editorViewState->pianoRoll.editMode = mode;
            return true;
        };
    editorServices.setParameterForeground = [editorViewState](const ParamInfo::Name name) {
        editorViewState->parameters.foreground = name;
        editorViewState->layout.bottomPanelVisible = true;
        editorViewState->layout.activeRegion = EditorViewGlobal::Region::Parameters;
        return true;
    };
    editorServices.setParameterBackground = [editorViewState](const ParamInfo::Name name) {
        editorViewState->parameters.background = name;
        editorViewState->layout.bottomPanelVisible = true;
        editorViewState->layout.activeRegion = EditorViewGlobal::Region::Parameters;
        return true;
    };
    editorServices.swapParameters = [editorViewState] {
        std::swap(editorViewState->parameters.foreground, editorViewState->parameters.background);
        editorViewState->layout.bottomPanelVisible = true;
        editorViewState->layout.activeRegion = EditorViewGlobal::Region::Parameters;
        return true;
    };
    editorServices.setParameterEditMode =
        [editorViewState](const EditorViewGlobal::ParameterEditMode mode) {
            editorViewState->parameters.editMode = mode;
            editorViewState->layout.bottomPanelVisible = true;
            editorViewState->layout.activeRegion = EditorViewGlobal::Region::Parameters;
            return true;
        };
    editorServices.setParameterValueViewport = [editorViewState](const double centerRatio,
                                                                 const double verticalScale) {
        editorViewState->parameters.centerRatio = centerRatio;
        editorViewState->parameters.verticalScale = verticalScale;
        editorViewState->layout.bottomPanelVisible = true;
        editorViewState->layout.activeRegion = EditorViewGlobal::Region::Parameters;
        return true;
    };
    editorServices.setActiveClip = [editorStableState](const int clipId) {
        editorStableState->activeClipId = clipId;
    };
    editorServices.setSelectedTrackIndex = [editorStableState](const int trackIndex) {
        editorStableState->selectedTrackIndex = trackIndex;
    };
    editorServices.setSelectedClips = [editorStableState](const QList<int> &clipIds,
                                                          const int primaryClipId) {
        editorStableState->selectedClipIds = clipIds;
        editorStableState->primaryClipId = primaryClipId;
    };
    editorServices.setSelectedNotes =
        [editorStableState](const int clipId, const QList<int> &noteIds, const int primaryNoteId) {
            editorStableState->activeClipId = clipId;
            editorStableState->selectedNoteIds = noteIds;
            editorStableState->primaryNoteId = primaryNoteId;
        };
    editorServices.setPianoRollQuantize = [editorStableState](const int quantize,
                                                              const bool enabled) {
        editorStableState->pianoRollQuantize = quantize;
        editorStableState->pianoRollQuantizeEnabled = enabled;
    };
    editorServices.setAutoPageTurn =
        [editorStableState](const Automation::EditorAutoPageTarget target, const bool enabled) {
            if (target == Automation::EditorAutoPageTarget::TrackPanel)
                editorStableState->trackAutoPageTurnEnabled = enabled;
            else
                editorStableState->pianoRollAutoPageTurnEnabled = enabled;
        };
    editorServices.focusVisibility = [](const HistoryFocus &) {
        return HistoryFocusVisibility::ScrollRequired;
    };
    editorServices.revealFocus = [editorViewState, editorStableState](const HistoryFocus &focus,
                                                                      const bool) {
        if (focus.kind == HistoryFocusKind::TrackClips) {
            editorViewState->layout.trackPanelVisible = true;
            editorViewState->layout.activeRegion = EditorViewGlobal::Region::TrackPanel;
            editorViewState->trackPanel.centerTick = (focus.tickStart + focus.tickEnd) * 0.5;
        } else {
            editorViewState->layout.bottomPanelVisible = true;
            editorViewState->layout.bottomPanelPageId = QStringLiteral("ClipEditor");
            editorViewState->layout.pianoRollVisible = true;
            editorViewState->layout.activeRegion = EditorViewGlobal::Region::PianoRoll;
            editorViewState->pianoRoll.centerTick = (focus.tickStart + focus.tickEnd) * 0.5;
            editorStableState->activeClipId = focus.containerId;
        }
        return true;
    };

    auto midiExportControl = std::make_shared<MidiExportTestControl>();
    ProjectInputTestControl projectInputControl;
    AudioPathUpdateTestControl audioPathUpdateControl;
    Automation::FileRuntimeServices fileServices;
    fileServices.listProjectFormats = [] {
        return QList<Automation::ProjectFormatDto>{
            {
             .id = QStringLiteral("dspx"),
             .displayName = QStringLiteral("DSPX"),
             .extensions = {QStringLiteral("*.dspx")},
             .canOpen = true,
             .canImport = true,
             },
            {
             .id = QStringLiteral("midi"),
             .displayName = QStringLiteral("MIDI"),
             .extensions = {QStringLiteral("*.mid"), QStringLiteral("*.midi")},
             .canOpen = true,
             .canImport = true,
             },
        };
    };
    fileServices.exportMidi = [midiExportControl,
                               holdRender = scenario == QStringLiteral("midiPublicationGate")](
                                  AppModel *, const QString &path,
                                  const Automation::MidiExportOptionsDto &, QString &error) {
        midiExportControl->entered.release();
        if (holdRender)
            midiExportControl->release.acquire();
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write("midi") != 4) {
            error = QStringLiteral("Test MIDI staging file could not be written");
            return false;
        }
        return true;
    };

    int documentSaveCount = 0;
    Automation::DocumentRuntimeServices documentServices;
    documentServices.serializeProject = [&documentSaveCount](const QString &, const AppModel *,
                                                             QByteArray &content, QString &) {
        content = QByteArrayLiteral("registry-save");
        ++documentSaveCount;
        return true;
    };

    AutomationTestSupport::TestRuntime fixture(
        std::move(editorServices), std::move(documentServices), std::move(fileServices), {},
        std::move(packageServices), {}, std::move(applicationServices),
        std::move(settingsServices));
    fixture.model().newProject();
    auto &runtime = fixture.runtime();

    QTemporaryDir directory;
    expect(directory.isValid(), QStringLiteral("test file root must be available"));

    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    expect(bool(fileGuard.setConfiguredRoots({directory.path()})),
           QStringLiteral("file guard roots must configure"));
    Automation::AdmissionLimits limits;
    limits.maximumGlobalInFlight = 8;
    limits.maximumBackgroundTasks = 1;
    Automation::AdmissionController admission(limits);
    Automation::PublicAutomationRegistry registry(
        runtime, access, fileGuard, admission,
        hostServices(runtime, &projectInputControl, &audioPathUpdateControl));

    if (scenario == QStringLiteral("audioPathRouting")) {
        verifyAudioPathUpdateRouting(registry, runtime, directory.path(), audioPathUpdateControl);
        return;
    }
    if (scenario == QStringLiteral("projectInputGuards")) {
        verifyProjectInputGuards(registry, fileGuard, directory.path(), projectInputControl,
                                 runtime.documentVersion().documentId);
        return;
    }
    if (scenario == QStringLiteral("midiPublicationGate")) {
        verifyMidiExportPublicationGate(registry, runtime, admission, fileGuard, directory.path(),
                                        *midiExportControl);
        return;
    }
    if (scenario == QStringLiteral("midiPreviewSelection")) {
        verifyMidiPreviewSelection(registry, fixture, directory.path(), *midiExportControl);
        return;
    }
    if (scenario == QStringLiteral("savePolicy")) {
        verifyCurrentDocumentSavePolicy(registry, fixture, directory.path(), documentSaveCount);
        return;
    }
    if (scenario == QStringLiteral("advancedApplication")) {
        verifyAdvancedApplicationBindings(registry, runtime, admission, builtinLyricRuleId,
                                          customLyricRuleId, *packageRefreshControl);
        return;
    }
    if (scenario == QStringLiteral("packageRefreshLifetime")) {
        verifyPackageRefreshLifetime(runtime, access, fileGuard, admission, *packageRefreshControl);
        return;
    }
    if (scenario == QStringLiteral("headlessAndNative")) {
        verifyHostCapabilityAndNativeJsonRpc(runtime, directory.path());
        return;
    }
    if (scenario == QStringLiteral("applicationLifecycle")) {
        const auto applicationInfo = registry.invoke(QStringLiteral("application.get_info"), {});
        expect(applicationInfo &&
                   applicationInfo.get().value(QStringLiteral("build_id")).toString() ==
                       QStringLiteral("registry-build-id") &&
                   applicationInfo.get().value(QStringLiteral("build_id")).toString() !=
                       applicationInfo.get().value(QStringLiteral("version")).toString(),
               QStringLiteral("application.get_info must expose the host build identifier"));

        const auto exitRequest =
            registry.invoke(QStringLiteral("application.request_exit"), {},
                            {.clientId = QStringLiteral("json-rpc-lifecycle"),
                             .source = Automation::InvocationSource::PublicJsonRpc});
        expect(
            exitRequest && exitRequest.get().value(QStringLiteral("accepted")).toBool() &&
                exitRequest.get().value(QStringLiteral("action")).toString() ==
                    QStringLiteral("exit") &&
                !exitRequest.get().value(QStringLiteral("discard_changes")).toBool() &&
                *terminationCalls == 1 &&
                *lastTerminationMode == Automation::ApplicationTerminationMode::Exit &&
                *lastTerminationSavePolicy ==
                    Automation::ApplicationTerminationSavePolicy::RejectUnsaved,
            QStringLiteral("application.request_exit must request non-interactive graceful exit"));

        *terminationResult = Automation::ApplicationTerminationRequestResult::UnsavedChanges;
        const auto rejectedRestart =
            registry.invoke(QStringLiteral("application.request_restart"), {});
        expect(!rejectedRestart &&
                   rejectedRestart.getError().code == Automation::AutomationErrorCode::Busy &&
                   rejectedRestart.getError().fieldPath == QStringLiteral("discard_changes") &&
                   *terminationCalls == 2 &&
                   *lastTerminationSavePolicy ==
                       Automation::ApplicationTerminationSavePolicy::RejectUnsaved,
               QStringLiteral("lifecycle requests must reject unsaved changes without prompting"));

        *terminationResult = Automation::ApplicationTerminationRequestResult::Accepted;
        const auto restartRequest = registry.invoke(QStringLiteral("application.request_restart"),
                                                    QJsonObject{
                                                        {QStringLiteral("discard_changes"), true}
        });
        expect(restartRequest &&
                   restartRequest.get().value(QStringLiteral("action")).toString() ==
                       QStringLiteral("restart") &&
                   restartRequest.get().value(QStringLiteral("discard_changes")).toBool() &&
                   *terminationCalls == 3 &&
                   *lastTerminationMode == Automation::ApplicationTerminationMode::Restart &&
                   *lastTerminationSavePolicy ==
                       Automation::ApplicationTerminationSavePolicy::Discard,
               QStringLiteral("discard_changes must opt into a non-interactive graceful restart"));

        return;
    }
    if (scenario == QStringLiteral("bindingAndPolicy")) {
        auto expectedIds = AutomationWire::publicToolIds();
        auto bindingIds = registry.bindingIds();
        std::sort(expectedIds.begin(), expectedIds.end());
        expect(bindingIds == expectedIds && registry.isComplete(),
               QStringLiteral("every declared editor contract must have exactly one binding"));

        const auto status = registry.invoke(QStringLiteral("application.get_status"), {},
                                            {.clientId = QStringLiteral("status")});
        expect(status && status.get().value(QStringLiteral("documents")).toArray().size() == 2 &&
                   status.get().value(QStringLiteral("windows")).toArray().size() == 2,
               QStringLiteral("status must enumerate all supplied documents and windows"));
        const auto *contract =
            AutomationWire::findPublicTool(QStringLiteral("application.get_status"));
        QVERIFY(contract && status);
        QVERIFY(AutomationWire::validateJsonValue(status.get(), contract->outputSchema).valid());
        auto oldSchema = contract->outputSchema;
        auto properties = oldSchema.value("properties").toObject();
        auto documents = properties.value("documents").toObject();
        documents.insert("maxItems", 1);
        properties.insert("documents", documents);
        oldSchema.insert("properties", properties);
        QVERIFY(!AutomationWire::validateJsonValue(status.get(), oldSchema).valid());
        QVERIFY(contract->minimumToolsetVersion > 1);

        for (const auto &tool : registry.contracts()) {
            if (tool.inputSchema.value("properties").toObject().contains("base_revision"))
                QVERIFY2(tool.minimumToolsetVersion >= 4, qPrintable(tool.operationId));
        }
        const auto *rename = AutomationWire::findPublicTool("tracks.rename");
        QVERIFY(rename);
        QJsonObject args{
            {"document_id", QUuid::createUuid().toString(QUuid::WithoutBraces)},
            {"track_id",    1                                                 },
            {"name",        "Lead"                                            }
        };
        const auto accepts = [&] {
            return AutomationWire::validateJsonValue(args, rename->inputSchema).valid();
        };
        QVERIFY(!accepts());
        args.insert("base_revision", 0);
        QVERIFY(accepts());
        args.insert("base_revision", -1);
        QVERIFY(!accepts());
        args.insert("base_revision", 1.5);
        QVERIFY(!accepts());
        args.insert("base_revision", 9007199254740992.0);
        QVERIFY(!accepts());

        const auto strictInput = registry.invoke(QStringLiteral("application.get_file_access"),
                                                 QJsonObject{
                                                     {QStringLiteral("unexpected"), true}
        },
                                                 {.clientId = QStringLiteral("strict-schema")});
        expect(!strictInput &&
                   strictInput.getError().code == Automation::AutomationErrorCode::InvalidArgument,
               QStringLiteral("strict input schemas must reject additional properties"));

        QTemporaryDir externalFiles;
        QVERIFY(externalFiles.isValid());
        const auto readPath = externalFiles.filePath(QStringLiteral("source.txt"));
        const auto writePath = externalFiles.filePath(QStringLiteral("output.txt"));
        QFile source(readPath);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write("input"), 5);
        source.close();
        const auto beforeReadback = runtime.documentVersion();
        const auto readGrant =
            fileGuard.addSessionGrant(readPath, Automation::FileAccessPurpose::Read);
        const auto writeGrant =
            fileGuard.addSessionGrant(writePath, Automation::FileAccessPurpose::Write);
        QVERIFY(readGrant && writeGrant);
        const auto accessBefore = fileGuard.snapshot();
        const auto fileAccess = registry.invoke(QStringLiteral("application.get_file_access"), {});
        QVERIFY(fileAccess);
        QCOMPARE(fileAccess.get().value(QStringLiteral("access_roots")).toArray(),
                 QJsonArray{QFileInfo(directory.path()).canonicalFilePath()});
        const auto grants = fileAccess.get().value(QStringLiteral("session_grants")).toArray();
        QCOMPARE(grants.size(), 2);
        QVERIFY(grants.contains(QJsonObject{
            {QStringLiteral("path"),   readGrant.get().canonicalPath},
            {QStringLiteral("access"), QStringLiteral("read")       }
        }));
        QVERIFY(grants.contains(QJsonObject{
            {QStringLiteral("path"),   writeGrant.get().canonicalPath},
            {QStringLiteral("access"), QStringLiteral("write")       }
        }));
        QCOMPARE(fileGuard.snapshot(), accessBefore);
        QVERIFY(fileGuard.authorize(readPath, Automation::FileAccessPurpose::Read));
        QVERIFY(fileGuard.authorize(writePath, Automation::FileAccessPurpose::Write));
        QVERIFY(!fileGuard.authorize(readPath, Automation::FileAccessPurpose::Write));
        fileGuard.clearSessionGrants();
        const auto clearedAccess =
            registry.invoke(QStringLiteral("application.get_file_access"), {});
        QVERIFY(clearedAccess);
        QVERIFY(clearedAccess.get().value(QStringLiteral("session_grants")).toArray().isEmpty());
        QCOMPARE(clearedAccess.get().value(QStringLiteral("access_roots")),
                 fileAccess.get().value(QStringLiteral("access_roots")));
        QVERIFY(!fileGuard.authorize(readPath, Automation::FileAccessPurpose::Read));
        QVERIFY(!fileGuard.authorize(writePath, Automation::FileAccessPurpose::Write));
        QVERIFY(fileGuard.authorize(directory.path(), Automation::FileAccessPurpose::Read));
        QCOMPARE(runtime.documentVersion(), beforeReadback);

        access.update(AutomationWire::ControlLevel::L1);
        const auto denied = registry.invoke(QStringLiteral("formats.list"), {},
                                            {.clientId = QStringLiteral("permission")});
        expect(!denied &&
                   denied.getError().code == Automation::AutomationErrorCode::PermissionDenied,
               QStringLiteral("L1 must deny an L2 tool"));
        access.update(AutomationWire::ControlLevel::Custom, {QStringLiteral("documents.get")});
        expect(
            access.isAllowed(QStringLiteral("application.get_status")) &&
                access.isAllowed(QStringLiteral("documents.get")) &&
                !access.isAllowed(QStringLiteral("tracks.set_color")),
            QStringLiteral("custom control level must retain L0 and only explicit business tools"));
        access.update(AutomationWire::ControlLevel::L3);

        return;
    }
    const auto publicEditingFixture = createPublicEditingFixture(registry, runtime);
    QVERIFY(publicEditingFixture.has_value());
    if (scenario == QStringLiteral("voiceAndSpeakerMix")) {
        access.update(AutomationWire::ControlLevel::L2);
        const auto deniedPackageLookup = registry.invoke(QStringLiteral("packages.list"), {});
        expect(!deniedPackageLookup && deniedPackageLookup.getError().code ==
                                           Automation::AutomationErrorCode::PermissionDenied,
               QStringLiteral("L2 voice workflows must not depend on the L3 packages domain"));
        verifyPublicVoiceAndSpeakerMix(registry, fixture, *publicEditingFixture, registrySinger,
                                       registrySingerV2, registrySpeakerV2, registrySpeakerV2B,
                                       singleSpeakerSinger, *packageCatalog);
        access.update(AutomationWire::ControlLevel::L3);
        return;
    }
    if (scenario == QStringLiteral("guiBindings")) {
        verifyAdvancedGuiBindings(registry, runtime, *publicEditingFixture, *editorViewState);
        return;
    }
    const auto beforePaging = runtime.documentVersion();
    const auto beforePagingModel = TestSupport::projectSnapshot(fixture.model());
    const auto *beforePagingUndo = fixture.history()->nextUndoEntry();
    QString notesCursor;
    QJsonValue nextNote;
    const auto verifyPages = [&](const QString &method, QJsonObject arguments,
                                 const QString &itemsKey) {
        arguments.insert(QStringLiteral("document_id"), beforePaging.documentId.toString());
        const auto complete = registry.invoke(method, arguments);
        QVERIFY(complete);
        const auto expected = complete.get().value(itemsKey).toArray();
        QVERIFY(expected.size() > 1);
        arguments.insert(QStringLiteral("limit"), 1);
        QString cursor;
        for (qsizetype index = 0; index < expected.size(); ++index) {
            if (!cursor.isEmpty())
                arguments.insert(QStringLiteral("cursor"), cursor);
            const auto page = registry.invoke(method, arguments);
            QVERIFY(page);
            QCOMPARE(page.get().value(itemsKey).toArray(), QJsonArray{expected.at(index)});
            cursor = page.get().value(QStringLiteral("next_cursor")).toString();
            QCOMPARE(cursor.isEmpty(), index + 1 == expected.size());
            if (index == 0 && itemsKey == QStringLiteral("notes")) {
                notesCursor = cursor;
                nextNote = expected.at(1);
            }
        }
    };
    verifyPages(QStringLiteral("tracks.list"), {}, QStringLiteral("tracks"));
    if (QTest::currentTestFailed())
        return;
    verifyPages(QStringLiteral("clips.list"),
                {
                    {QStringLiteral("track_id"), publicEditingFixture->trackId.value()}
    },
                QStringLiteral("clips"));
    if (QTest::currentTestFailed())
        return;
    verifyPages(QStringLiteral("notes.list"),
                {
                    {QStringLiteral("clip_id"), publicEditingFixture->noteClipId.value()}
    },
                QStringLiteral("notes"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!notesCursor.isEmpty());
    QCOMPARE(runtime.documentVersion(), beforePaging);
    QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforePagingModel);
    QCOMPARE(fixture.history()->nextUndoEntry(), beforePagingUndo);

    auto renameArguments = commandArguments(beforePaging);
    renameArguments.insert(QStringLiteral("track_id"), publicEditingFixture->trackId.value());
    renameArguments.insert(QStringLiteral("name"), QStringLiteral("Renamed between pages"));
    QVERIFY(registry.invoke(QStringLiteral("tracks.rename"), renameArguments));
    const auto afterRename = runtime.documentVersion();
    const auto afterRenameModel = TestSupport::projectSnapshot(fixture.model());
    const auto *afterRenameUndo = fixture.history()->nextUndoEntry();
    const auto continuedPage =
        registry.invoke(QStringLiteral("notes.list"),
                        QJsonObject{
                            {QStringLiteral("document_id"), beforePaging.documentId.toString()      },
                            {QStringLiteral("clip_id"),     publicEditingFixture->noteClipId.value()},
                            {QStringLiteral("limit"),       1                                       },
                            {QStringLiteral("cursor"),      notesCursor                             },
    });
    QVERIFY(continuedPage);
    QCOMPARE(continuedPage.get().value("notes").toArray(), QJsonArray{nextNote});
    QCOMPARE(continuedPage.get().value("document").toObject().value("revision").toInteger(),
             static_cast<qint64>(afterRename.revision));
    QCOMPARE(runtime.documentVersion(), afterRename);
    QCOMPARE(TestSupport::projectSnapshot(fixture.model()), afterRenameModel);
    QCOMPARE(fixture.history()->nextUndoEntry(), afterRenameUndo);
    QVERIFY(runtime.history().undo(Automation::CommandContext{
        .expected = afterRename,
        .source = Automation::InvocationSource::Test,
    }));
    QCOMPARE(TestSupport::projectSnapshot(fixture.model()), beforePagingModel);
    QCOMPARE(fixture.history()->nextUndoEntry(), beforePagingUndo);

    Automation::CurveDraftDto rangedAnchor;
    rangedAnchor.type = Automation::CurveDraftDto::Type::Anchor;
    rangedAnchor.nodes = {
        {0,    6000, AnchorNode::Linear },
        {500,  6100, AnchorNode::Hermite},
        {1000, 6200, AnchorNode::Linear },
    };
    const auto seededParameter = runtime.parameters().replaceParameter(
        Automation::CommandContext{
            .expected = runtime.documentVersion(),
            .source = Automation::InvocationSource::Test,
        },
        publicEditingFixture->scalarClipId, ParamInfo::Pitch, Param::Edited, {rangedAnchor});
    const auto rangedParameter = registry.invoke(
        QStringLiteral("parameters.get"),
        QJsonObject{
            {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()},
            {QStringLiteral("clip_id"),     publicEditingFixture->scalarClipId.value()     },
            {QStringLiteral("name"),        QStringLiteral("pitch")                        },
            {QStringLiteral("layer"),       QStringLiteral("edited")                       },
            {QStringLiteral("range"),
             QJsonObject{
                 {QStringLiteral("start"), 400},
                 {QStringLiteral("end"), 600},
             }                                                                             },
    });
    QJsonArray rangedNodes;
    if (rangedParameter) {
        const auto curves = rangedParameter.get()
                                .value(QStringLiteral("snapshot"))
                                .toObject()
                                .value(QStringLiteral("curves"))
                                .toArray();
        if (curves.size() == 1)
            rangedNodes = curves.first().toObject().value(QStringLiteral("nodes")).toArray();
    }
    expect(seededParameter && rangedParameter && rangedNodes.size() == 3 &&
               rangedNodes.first().toObject().value(QStringLiteral("position")).toInt() == 0 &&
               rangedNodes.last().toObject().value(QStringLiteral("position")).toInt() == 1000,
           QStringLiteral("a ranged parameter query must preserve each intersecting anchor "
                          "curve as a complete shape"));

    auto *longClip = fixture.model().findClipById(publicEditingFixture->scalarClipId.value());
    if (longClip) {
        longClip->setStart(1);
        longClip->setLength(std::numeric_limits<int>::max());
    }
    const auto rangedClips = registry.invoke(
        QStringLiteral("clips.list"),
        QJsonObject{
            {QStringLiteral("document_id"), runtime.documentVersion().documentId.toString()},
            {QStringLiteral("range"),
             QJsonObject{
                 {QStringLiteral("start"), std::numeric_limits<int>::max() - 1},
                 {QStringLiteral("end"), std::numeric_limits<int>::max()},
             }                                                                             },
    });
    bool containsLongClip = false;
    if (rangedClips) {
        for (const auto &value : rangedClips.get().value(QStringLiteral("clips")).toArray()) {
            containsLongClip |= value.toObject().value(QStringLiteral("clip_id")).toInt() ==
                                publicEditingFixture->scalarClipId.value();
        }
    }
    expect(longClip && rangedClips && containsLongClip,
           QStringLiteral("clip range filtering must use widened end arithmetic"));
}

void AutomationProtocolTests::rejectedInputs_data() {
    QTest::addColumn<QString>("operation");
    QTest::addColumn<QJsonObject>("arguments");
    QTest::addColumn<bool>("documentContext");
    QTest::newRow("track-cannot-inject-clips")
        << QStringLiteral("tracks.insert")
        << QJsonObject{{"index", 0}, {"tracks", QJsonArray{QJsonObject{{"clips", QJsonArray{}}}}}}
        << true;
    QTest::newRow("clip-cannot-inject-notes")
        << QStringLiteral("clips.insert")
        << QJsonObject{{"clips", QJsonArray{QJsonObject{
            {"track_id", 1}, {"start", 0}, {"notes", QJsonArray{}}}}}}
        << true;
    QTest::newRow("oversized-idempotency-key")
        << QStringLiteral("tracks.insert")
        << QJsonObject{{"index", 0}, {"tracks", QJsonArray{QJsonObject{}}},
                       {"idempotency_key", QString(AutomationWire::MaximumIdempotencyKeyLength + 1, u'k')}}
        << true;
    QTest::newRow("public-rename-does-not-advertise-preview")
        << QStringLiteral("tracks.rename")
        << QJsonObject{{"track_id", 1}, {"name", "After"}, {"validate_only", true}} << true;
    QTest::newRow("replacement-idempotency-is-unsupported")
        << QStringLiteral("documents.new")
        << QJsonObject{{"discard_changes", true}, {"idempotency_key", "unsupported"}} << false;
    QTest::newRow("replacement-rejects-string-boolean")
        << QStringLiteral("documents.new")
        << QJsonObject{{"discard_changes", "true"}} << false;
    QTest::newRow("exit-rejects-string-boolean")
        << QStringLiteral("application.request_exit")
        << QJsonObject{{"discard_changes", "true"}} << false;
}

void AutomationProtocolTests::rejectedInputs() {
    QFETCH(QString, operation);
    QFETCH(QJsonObject, arguments);
    QFETCH(bool, documentContext);
    AutomationTestSupport::TestRuntime fixture;
    fixture.model().newProject();
    auto &runtime = fixture.runtime();
    const auto before = runtime.documentVersion();
    const auto projectBefore = runtime.project().getProject(before.documentId);
    const auto historyBefore = runtime.history().getState(before.documentId);
    QVERIFY(projectBefore);
    QVERIFY(historyBefore);
    if (documentContext)
        arguments = mergeCommandArguments(before, arguments);
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    Automation::PublicAutomationRegistry registry(runtime, access, fileGuard, admission);
    const auto result = registry.invoke(operation, arguments);
    QVERIFY(!result);
    QCOMPARE(result.getError().code, Automation::AutomationErrorCode::InvalidArgument);
    QCOMPARE(runtime.documentVersion().revision, before.revision);
    QCOMPARE(runtime.documentVersion().documentId, before.documentId);
    const auto projectAfter = runtime.project().getProject(before.documentId);
    const auto historyAfter = runtime.history().getState(before.documentId);
    QVERIFY(projectAfter);
    QVERIFY(historyAfter);
    QCOMPARE(projectAfter.get().tracks.size(), projectBefore.get().tracks.size());
    QCOMPARE(historyAfter.get().canUndo, historyBefore.get().canUndo);
    QCOMPARE(historyAfter.get().canRedo, historyBefore.get().canRedo);
}

void AutomationProtocolTests::sharedEditingScenario_data() {
    QTest::addColumn<QString>("adapter");
    for (const auto *name : {"facade", "registry", "native", "mcp"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void AutomationProtocolTests::sharedEditingScenario() {
    QFETCH(QString, adapter);
    AutomationTestSupport::TestRuntime fixture;
    fixture.model().newProject();
    auto &runtime = fixture.runtime();
    Automation::TrackDraftDto draft;
    draft.name = QStringLiteral("Before");
    draft.gain = 1.0;
    const auto inserted = runtime.project().insertTrack(
        {.expected = runtime.documentVersion(), .source = Automation::InvocationSource::Test}, 0,
        draft);
    QVERIFY(inserted);
    QVERIFY(!inserted.get().affectedObjects.isEmpty());
    const Automation::TrackId trackId(inserted.get().affectedObjects.first().value);
    const auto initial = runtime.documentVersion();
    Automation::AutomationAccessPolicy access(AutomationWire::ControlLevel::L3);
    Automation::AutomationFileGuard fileGuard;
    Automation::AdmissionController admission;
    Automation::PublicAutomationRegistry registry(runtime, access, fileGuard, admission);
    Automation::NativeJsonRpcDispatcher native(registry);
    Automation::McpRequestDispatcher mcp(
        registry,
        {.name = QStringLiteral("Shared Editing Scenario"), .version = QStringLiteral("1")});

    QJsonObject wireError;
    // Share business inputs and state assertions across adapters.
    const auto execute = [&](const QString &operation, const Automation::DocumentVersion &version,
                             const bool validateOnly) -> QString {
        if (adapter == QStringLiteral("facade")) {
            Automation::CommandContext context{.expected = version,
                                               .validateOnly = validateOnly,
                                               .source = Automation::InvocationSource::Test};
            const auto result =
                operation == QStringLiteral("tracks.rename")
                    ? runtime.project().renameTrack(context, trackId, QStringLiteral("After"))
                    : runtime.history().undo(context);
            return result ? QString{} : Automation::errorCodeName(result.getError().code);
        }
        auto arguments = commandArguments(version);
        if (operation == QStringLiteral("tracks.rename")) {
            arguments.insert(QStringLiteral("track_id"), trackId.value());
            arguments.insert(QStringLiteral("name"), QStringLiteral("After"));
        }
        if (adapter == QStringLiteral("registry")) {
            const auto result = registry.invoke(operation, arguments);
            return result ? QString{} : Automation::errorCodeName(result.getError().code);
        }
        if (adapter == QStringLiteral("native")) {
            const auto response =
                native.dispatch(nativeRequest(QStringLiteral("shared"), operation, arguments),
                                QStringLiteral("shared"));
            if (!response.contains(QStringLiteral("error")))
                return {};
            wireError = nativeErrorData(response);
            return wireError.value(QStringLiteral("code")).toString();
        }
        AutomationWire::Mcp::RequestEnvelope request{
            .id = QStringLiteral("shared"),
            .method = QString::fromLatin1(AutomationWire::Mcp::ToolsCallMethod),
            .params = {{QStringLiteral("name"), operation},
                       {QStringLiteral("arguments"), arguments}},
            .protocolVersion = QString::fromLatin1(AutomationWire::Mcp::ProtocolVersion),
            .name = operation,
        };
        const auto response = mcp.dispatch(request, QStringLiteral("shared"));
        if (response.contains(QStringLiteral("error")))
            return QStringLiteral("protocol_error");
        const auto result = response.value(QStringLiteral("result")).toObject();
        if (!result.value(QStringLiteral("isError")).toBool())
            return {};
        wireError = result.value(QStringLiteral("structuredContent")).toObject();
        return wireError.value(QStringLiteral("code")).toString();
    };
    const auto trackName = [&]() -> QString {
        const auto project = runtime.project().getProject(runtime.documentVersion().documentId);
        if (!project)
            return {};
        for (const auto &track : project.get().tracks) {
            if (track.id == trackId)
                return track.data.name;
        }
        return {};
    };

    if (adapter == QStringLiteral("facade")) {
        QCOMPARE(execute(QStringLiteral("tracks.rename"), initial, true), QString{});
        QCOMPARE(runtime.documentVersion().revision, initial.revision);
        QCOMPARE(trackName(), QStringLiteral("Before"));
    }
    QCOMPARE(execute(QStringLiteral("tracks.rename"), initial, false), QString{});
    QCOMPARE(runtime.documentVersion().revision, initial.revision + 1);
    QCOMPARE(trackName(), QStringLiteral("After"));
    QCOMPARE(execute(QStringLiteral("tracks.rename"), initial, false),
             QStringLiteral("revision_conflict"));
    if (adapter == QStringLiteral("native") || adapter == QStringLiteral("mcp")) {
        QCOMPARE(wireError.value("base_revision").toInteger(-1),
                 static_cast<qint64>(initial.revision));
        QCOMPARE(wireError.value("actual_revision").toInteger(-1),
                 static_cast<qint64>(initial.revision + 1));
        QCOMPARE(wireError.value("reason").toString(), QStringLiteral("target_changed"));
        QCOMPARE(wireError.value("field_path").toString(), QStringLiteral("name"));
        QCOMPARE(wireError.value("object").toObject().value("id").toInt(-1), trackId.value());
        QCOMPARE(wireError.value("changed_at").toInteger(-1),
                 static_cast<qint64>(initial.revision + 1));
    }
    QCOMPARE(trackName(), QStringLiteral("After"));
    QCOMPARE(execute(QStringLiteral("history.undo"), runtime.documentVersion(), false), QString{});
    QCOMPARE(trackName(), QStringLiteral("Before"));
}
