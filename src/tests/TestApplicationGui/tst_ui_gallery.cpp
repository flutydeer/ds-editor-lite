#include "tst_application_gui.h"
#include "TransportInput.h"
#include "UI/Views/Common/TimelineMarkerPopup.h"
#include "UI/Views/TrackEditor/TrackCanvasItem.h"
#include "UI/Views/TrackEditor/InfoLane/InfoLaneItem.h"
#include "../TestSupport/OptionsPanelFixture.h"
#include <QStyleHints>
#include <QStyle>
#ifdef Q_OS_WIN
#  include <QtGui/private/qguiapplication_p.h>
#endif
#include "QuickParameterInputs.h"
#include "EditorFrameProfile.h"

#include "../TestSupport/MainWindowFixture.h"
#include "../TestSupport/MainMenuControls.h"
#include "../TestSupport/QuickPianoCoordinates.h"
#include "../TestSupport/VoicebankFixture.h"
#include "../TestSupport/WaveFixture.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/PlaybackController.h"
#include "Controller/AudioDecodingController.h"
#include "Model/AppOptions/AppOptions.h"
#include "Model/AppStatus/AppStatus.h"
#include "Model/Utils/ParamUtils.h"
#include "Modules/Audio/AudioExporter.h"
#include "Modules/Audio/AudioSettings.h"
#include "Modules/ProjectConverters/MidiBatchImportDialog.h"
#include "Modules/ProjectConverters/MidiConfigPage.h"
#include "Modules/ProjectFormats/ProjectImportConfigDialog.h"
#include "Modules/FillLyric/Utils/LyricLanguageContext.h"
#include "Modules/FillLyric/Views/LyricPreviewItem.h"
#include "UI/Dialogs/Audio/AudioExportDialog.h"
#include "UI/Dialogs/Audio/AudioExportProgressDialog.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include "UI/Dialogs/Base/RestartDialog.h"
#include "UI/Dialogs/Base/TaskDialog.h"
#include "UI/Dialogs/Extractor/ExtractPitchParamDialog.h"
#include "UI/Dialogs/FillLyric/LyricDialog.h"
#include "LyricInput.h"
#include "../TestSupport/LyricRuleItems.h"
#include "UI/Dialogs/Help/AboutDialog.h"
#include "UI/Dialogs/Note/PhonemeEditorDialog.h"
#include "UI/Dialogs/Note/QuantizeDialog.h"
#include "UI/Dialogs/Options/AppOptionsDialog.h"
#include "UI/Dialogs/PackageManager/PackageManagerDialog.h"
#include "UI/Dialogs/ResourceCheck/ResourceCheckDialog.h"
#include "UI/Dialogs/Search/SearchDialog.h"
#include "UI/Dialogs/SpeakerMix/SpeakerMixDialog.h"
#include "../TestSupport/SpeakerMixInput.h"
#include "UI/Dialogs/Timeline/EditTempoDialog.h"
#include "UI/Dialogs/Timeline/EditTimeSignatureDialog.h"
#include "UI/Views/ClipEditor/ClipEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorView.h"
#include "UI/Views/ClipEditor/ParamEditor/ParamEditorCanvas.h"
#include "UI/Views/TrackEditor/TrackEditorView.h"
#include "UI/Views/ClipEditor/PianoRoll/PianoRollContextMenuController.h"
#include "UI/Views/ClipEditor/AudioView/AudioCanvasItem.h"
#include "../TestSupport/QuickItems.h"
#include "../TestSupport/EditorContextMenus.h"
#include "UI/Views/MainTitleBar/ProjectPopupWindow.h"
#include "UI/Views/MainTitleBar/PlaybackView.h"
#include "UI/Views/MainTitleBar/TimeComboBox.h"
#include "UI/Views/MainTitleBar/TimecodePopup.h"
#include "UI/Views/MainTitleBar/TitleBarComboBox.h"
#include "UI/Window/DetachedPanelWindow.h"
#include "UI/Window/EditorWorkspaceHost.h"
#include "UI/Window/DocumentWindowManager.h"
#include "UI/Window/LogWindow.h"
#include "UI/Window/TaskWindow.h"
#include "Utils/WindowChromeCapture.h"

#include <lite/GUI/Utils/WindowFrameUtils.h>
#include "UI/Views/Common/EditorScrollBars.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/AudioClip.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/Tasking/Task.h>
#include <lite/Tasking/TaskManager.h>

#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QImage>
#include <QFile>
#include <QSaveFile>
#include <QScreen>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include "../TestSupport/WindowDialogs.h"
#include <QPainter>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QScopedValueRollback>
#include <QTimer>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QStringList>
#include <QtMath>

#include <numbers>
#include <memory>
#include <optional>
#include <utility>
#include <algorithm>
#include <stdexcept>
#include <exception>

namespace {
    using TestSupport::pianoPoint;

    QImage captureQuickViewport(QQuickWindow &surface, const QQuickItem &viewport) {
        WindowChromeCapture::movePointerAway(surface);
        return TestSupport::grabQuickItem(surface, viewport);
    }

    void openClipTitle(TrackCanvasItem &canvas, const Clip &clip) {
        auto *item = &canvas;
        auto *surface = canvas.window();
        QVERIFY(surface);
        surface->requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), surface);
        QTRY_VERIFY(item->clipPresentation(clip.id()).has_value());
        const auto title =
            item->clipPresentation(clip.id())->titleViewportRect.intersected(item->boundingRect());
        QVERIFY(!title.isEmpty());
        const auto point = item->mapToScene(title.center()).toPoint();
        QTest::mouseDClick(surface, Qt::LeftButton, {}, point);
    }

    // Keep the task at a reproducible progress point during capture.
    class GalleryTask final : public Task {
    protected:
        void runTask() override {
            while (!isTerminateRequested())
                QThread::msleep(20);
        }
    };

    enum class Module {
        Workspace,
        Tracks,
        Notes,
        Lyrics,
        Mixing,
        Audio,
        Packages,
        Settings,
        Diagnostics
    };

    QString moduleTitle(const Module module) {
        switch (module) {
            case Module::Workspace:
                return QStringLiteral("Project & workspace");
            case Module::Tracks:
                return QStringLiteral("Tracks & timeline");
            case Module::Notes:
                return QStringLiteral("Notes & pitch editing");
            case Module::Lyrics:
                return QStringLiteral("Lyrics & pronunciation");
            case Module::Mixing:
                return QStringLiteral("Voice & mixing");
            case Module::Audio:
                return QStringLiteral("Audio & project I/O");
            case Module::Packages:
                return QStringLiteral("Packages & resources");
            case Module::Settings:
                return QStringLiteral("Preferences");
            case Module::Diagnostics:
                return QStringLiteral("Tasks & diagnostics");
        }
        Q_UNREACHABLE();
    }

    QString moduleId(const Module module) {
        static const QStringList ids{"01-workspace", "02-tracks",   "03-notes",
                                     "04-lyrics",    "05-mixing",   "06-audio",
                                     "07-packages",  "08-settings", "09-diagnostics"};
        return ids.at(static_cast<int>(module));
    }

    QString captureTheme() {
        return qEnvironmentVariable("LITE_CAPTURE_THEME", "light");
    }

    QJsonArray rectJson(const QRect &rect) {
        return {rect.x(), rect.y(), rect.width(), rect.height()};
    }

    void requireCapture(bool success, const QString &message) {
        if (!success)
            throw std::runtime_error(message.toStdString());
    }

    constexpr QSize lyricCaptureSize(960, 640);

    void sizeLyricDialogForCapture(LyricDialog &dialog) {
        dialog.resize(lyricCaptureSize);
        requireCapture(QTest::qWaitFor([&] {
                           const auto *root = dialog.rootObject();
                           return dialog.size() == lyricCaptureSize && root &&
                                  root->size() == QSizeF(lyricCaptureSize);
                       }), QStringLiteral("The lyric dialog did not lay out its capture size"));
    }

    void selectLyricGalleryTab(LyricDialog &dialog, int index, const QString &title) {
        dialog.setCurrentTab(index);
        sizeLyricDialogForCapture(dialog);
        auto *tabs = TestSupport::lyricRuleControl(dialog.formItem(), QStringLiteral("lyricTabs"));
        requireCapture(QTest::qWaitFor([&] {
                           return dialog.currentTab() == index &&
                               TestSupport::findQuickItem(tabs, [&title](const QQuickItem *item) {
                                   return item->isVisible() && item->property("checked").toBool() &&
                                       item->property("text").toString() == title;
                               });
                       }), QStringLiteral("The lyric gallery tab was not selected: %1").arg(title));
    }

    void activateLyricGalleryButton(QQuickItem *page, const QString &name) {
        QQuickItem *button = nullptr;
        requireCapture(QTest::qWaitFor([&] {
                           button = LyricInput::item(page, name);
                           return button && button->isVisible() && button->isEnabled();
                       }) && QMetaObject::invokeMethod(button, "click"),
                       QStringLiteral("Could not activate lyric gallery button %1").arg(name));
    }

    class Gallery {
    public:
        enum class Capture { NativeWindow, WindowsVisibleFrame };

        explicit Gallery(const QString &outputDirectory) : m_output(outputDirectory) {
        }

        void addReference(const Module module, const QString &title, const QString &name) {
            const QFileInfo sourceInfo(m_output.filePath(name));
            QFile report(sourceInfo.dir().filePath(sourceInfo.completeBaseName() + ".json"));
            QString method = QStringLiteral("reference-image");
            QJsonObject client;
            if (report.open(QIODevice::ReadOnly)) {
                const auto metadata = QJsonDocument::fromJson(report.readAll()).object();
                method = metadata.value(QStringLiteral("captureMethod")).toString(method);
                for (const auto key : {"devicePixelRatio", "frameMargins", "contentsRect"})
                    client.insert(key, metadata.value(key));
            }
            const auto moduleDirectory = QStringLiteral("modules/%1").arg(moduleId(module));
            if (QDir::cleanPath(sourceInfo.absolutePath()) ==
                QDir::cleanPath(QDir(m_output.filePath(moduleDirectory)).absolutePath())) {
                addImage(module, title, sourceInfo.filePath(), method, client);
                return;
            }
            const auto path = imagePath(module, title);
            requireCapture(
                m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            // References belong beside the module's other original captures too.
            QFile source(m_output.filePath(name));
            requireCapture(source.open(QIODevice::ReadOnly), source.errorString());
            QSaveFile destination(path);
            requireCapture(destination.open(QIODevice::WriteOnly), destination.errorString());
            const auto bytes = source.readAll();
            requireCapture(source.error() == QFileDevice::NoError, source.errorString());
            requireCapture(destination.write(bytes) == bytes.size(), destination.errorString());
            requireCapture(destination.commit(), destination.errorString());
            addImage(module, title, path, method, client);
        }

        void show(QQuickWindow &window, Module module, const QString &title) {
            const auto hide = qScopeGuard([&] { window.hide(); });
            captureWindow(window, module, title, Capture::NativeWindow, true);
        }

        void take(QQuickWindow &window, Module module, const QString &title,
                  Capture capture = Capture::NativeWindow) {
            captureWindow(window, module, title, capture, false);
        }

        void takeQuick(QQuickWindow &window, Module module, const QString &title,
                       std::optional<QRectF> sceneRect = std::nullopt) {
            requireCapture(WindowChromeCapture::prepareFrame(window),
                           QStringLiteral("Window did not present a frame: %1").arg(title));
            const auto frame =
                sceneRect ? TestSupport::grabQuickRect(window, *sceneRect) : window.grabWindow();
            addQuickFrame(frame, module, title);
        }

        void addQuickFrame(const QImage &frame, Module module, const QString &title) {
            requireCapture(m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                           QStringLiteral("Screenshot directory creation failed"));
            const auto path = imagePath(module, title);
            requireCapture(!frame.isNull() && frame.save(path),
                           QStringLiteral("Screenshot operation failed: %1").arg(title));
            addImage(module, title, path, QStringLiteral("qt-quick-window"));
        }

        void writeSheet() const {
            requireCapture(!m_entries.isEmpty(), QStringLiteral("No screenshots were requested"));
            QList<Module> modules;
            for (const auto &entry : m_entries) {
                if (!modules.contains(entry.module))
                    modules.append(entry.module);
            }
            std::sort(modules.begin(), modules.end());
            constexpr int margin = 64;
            constexpr int columnGap = 48;
            constexpr int rowGap = 44;
            constexpr int sectionGap = 64;
            constexpr int headingHeight = 52;
            constexpr int headingGap = 24;
            constexpr int captionGap = 12;
            constexpr int minimumCaptionWidth = 320;
            QFont headingFont = QApplication::font();
            headingFont.setPixelSize(40);
            headingFont.setBold(true);
            QFont captionFont = headingFont;
            captionFont.setPixelSize(22);
            captionFont.setBold(false);
            const QFontMetrics captionMetrics(captionFont);

            struct Placement {
                const Entry *entry;
                QRect image;
                QRect caption;
                int row;
            };

            struct Section {
                Module module;
                QRect heading;
                QRect bounds;
                QList<Placement> images;
            };

            // Measure every module at a candidate width using the same flow as painting.
            // Narrow dialogs consume only their own width (or a readable caption width).
            const auto layout = [&](const int width, QList<Section> *result = nullptr) {
                int y = margin;
                for (const auto module : modules) {
                    QList<const Entry *> entries;
                    for (const auto &entry : m_entries) {
                        if (entry.module == module)
                            entries.append(&entry);
                    }
                    if (entries.isEmpty())
                        continue;
                    const int sectionTop = y;
                    Section section{
                        module, QRect(margin, y, width - 2 * margin, headingHeight), {}, {}};
                    y += headingHeight + headingGap;
                    int x = margin;
                    int rowImageHeight = 0;
                    int row = 0;
                    qsizetype rowStart = 0;
                    const auto finishRow = [&] {
                        int bottom = y;
                        for (qsizetype i = rowStart; i < section.images.size(); ++i) {
                            auto &placement = section.images[i];
                            placement.image.moveTop(
                                y + (rowImageHeight - placement.image.height()) / 2);
                            placement.caption.moveTop(placement.image.bottom() + 1 + captionGap);
                            bottom = qMax(bottom, placement.caption.bottom() + 1);
                        }
                        y = bottom;
                    };
                    for (const auto *entry : entries) {
                        const int itemWidth = qMax(minimumCaptionWidth, entry->image.width());
                        if (x > margin && x + itemWidth > width - margin) {
                            finishRow();
                            y += rowGap;
                            x = margin;
                            rowImageHeight = 0;
                            ++row;
                            rowStart = section.images.size();
                        }
                        const int captionHeight =
                            captionMetrics
                                .boundingRect(QRect(0, 0, itemWidth, 10000),
                                              Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                                              entry->title)
                                .height();
                        const int imageX = x + (itemWidth - entry->image.width()) / 2;
                        section.images.append({entry, QRect(QPoint(imageX, y), entry->image.size()),
                                               QRect(x, y + entry->image.height() + captionGap,
                                                     itemWidth, captionHeight),
                                               row});
                        rowImageHeight = qMax(rowImageHeight, entry->image.height());
                        x += itemWidth + columnGap;
                    }
                    finishRow();
                    section.bounds = QRect(0, sectionTop - 24, width, y - sectionTop + 48);
                    if (result)
                        result->append(std::move(section));
                    y += sectionGap;
                }
                return y - sectionGap + margin;
            };
            int minimumWidth = minimumCaptionWidth + 2 * margin;
            for (const auto &entry : m_entries)
                minimumWidth = qMax(minimumWidth, entry.image.width() + 2 * margin);
            const QFontMetrics headingMetrics(headingFont);
            for (const auto module : modules)
                minimumWidth =
                    qMax(minimumWidth,
                         headingMetrics.horizontalAdvance(moduleTitle(module)) + 2 * margin);
            // Each module wraps independently at this maximum, with no aspect
            // target or column count. Stacking more modules only adds height.
            constexpr int maximumRowWidth = 5120;
            requireCapture(
                minimumWidth <= maximumRowWidth,
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            const auto contentWidth = [&](const QList<Section> &sections) {
                int right = minimumWidth - margin;
                for (const auto &section : sections) {
                    for (const auto &placement : section.images)
                        right = qMax(right, placement.caption.right() + 1);
                }
                return right + margin;
            };
            QList<Section> sections;
            const int sheetHeight = layout(maximumRowWidth, &sections);
            const int sheetWidth = contentWidth(sections);
            for (auto &section : sections) {
                section.heading.setWidth(sheetWidth - 2 * margin);
                section.bounds.setWidth(sheetWidth);
            }
            QImage sheet(sheetWidth, sheetHeight, QImage::Format_RGB32);
            requireCapture(
                !sheet.isNull(),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            const bool dark = captureTheme() == QStringLiteral("dark");
            sheet.fill(QColor(dark ? "#353f50" : "#c4cdd9"));
            QPainter painter(&sheet);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.setPen(QColor(dark ? "#e6eaf0" : "#182433"));
            QJsonArray sectionReports;
            for (const auto &section : sections) {
                painter.setFont(headingFont);
                // A section has only a full-width heading. No rule or explanatory subtitle.
                painter.drawText(section.heading, Qt::AlignLeft | Qt::AlignVCenter,
                                 moduleTitle(section.module));
                painter.setFont(captionFont);
                QJsonArray imageReports;
                for (const auto &placement : section.images) {
                    const auto &entry = *placement.entry;
                    painter.drawImage(placement.image.topLeft(), entry.image);
                    painter.drawText(placement.caption,
                                     Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                                     entry.title);
                    QJsonObject shot{
                        {"caption",       entry.title                                   },
                        {"file",          m_output.relativeFilePath(entry.path)         },
                        {"captureMethod", entry.captureMethod                           },
                        {"sourceSize",
                         QJsonArray{entry.sourceSize.width(), entry.sourceSize.height()}},
                        {"imageRect",     rectJson(placement.image)                     },
                        {"captionRect",   rectJson(placement.caption)                   },
                        {"row",           placement.row                                 }
                    };
                    for (auto it = entry.client.begin(); it != entry.client.end(); ++it)
                        shot.insert(it.key(), it.value());
                    imageReports.append(shot);
                }
                sectionReports.append(QJsonObject{
                    {"id",          moduleId(section.module)                                             },
                    {"title",       moduleTitle(section.module)                                          },
                    {"file",        QStringLiteral("modules/%1/review.png").arg(moduleId(section.module))},
                    {"headingRect", rectJson(section.heading)                                            },
                    {"images",      imageReports                                                         }
                });
            }
            painter.end();
            requireCapture(
                sheet.save(m_output.filePath(QStringLiteral("ui-review.png"))),
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
            for (qsizetype i = 0; i < sections.size(); ++i) {
                const auto path = m_output.filePath(
                    QStringLiteral("modules/%1/review.png").arg(moduleId(sections.at(i).module)));
                requireCapture(
                    sheet.copy(sections.at(i).bounds).save(path),
                    QStringLiteral(
                        "Screenshot directory, image allocation or summary write failed"));
            }
            const QJsonObject report{
                {"complete", true                                      },
                {"theme",    captureTheme()                            },
                {"themeId",  ThemeManager::instance()->currentThemeId()},
                {"size",     QJsonArray{sheet.width(), sheet.height()} },
                {"layout",   QStringLiteral("flow")                    },
                {"sections", sectionReports                            }
            };
            QSaveFile manifest(m_output.filePath(QStringLiteral("ui-review.json")));
            requireCapture(manifest.open(QIODevice::WriteOnly), manifest.errorString());
            const auto json = QJsonDocument(report).toJson();
            requireCapture(manifest.write(json) == json.size(), manifest.errorString());
            requireCapture(manifest.commit(), manifest.errorString());
            qInfo("Wrote %lld screenshots in %lld UI modules to ui-review.png",
                  static_cast<long long>(m_entries.size()),
                  static_cast<long long>(sections.size()));
        }

    private:
        void captureWindow(QQuickWindow &window, Module module, const QString &title,
                           Capture capture, bool showWindow) {
            if (showWindow) {
                window.show();
                window.requestActivate();
            }
            requireCapture(QTest::qWaitForWindowExposed(&window),
                           QStringLiteral("Window was not exposed: %1").arg(title));
            requireCapture(m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                           QStringLiteral("Screenshot directory creation failed"));
            const auto path = imagePath(module, title);
            QString method;
            const auto bounds = capture == Capture::WindowsVisibleFrame
                                    ? WindowFrameUtils::CaptureBounds::WindowsVisibleFrame
                                    : WindowFrameUtils::CaptureBounds::Default;
            requireCapture(WindowChromeCapture::save(window, path, method, bounds),
                           QStringLiteral("Screenshot operation failed: %1").arg(title));
            QJsonObject metadata;
            metadata.insert("devicePixelRatio", window.devicePixelRatio());
            metadata.insert("contentsRect", rectJson(QRect(QPoint(), window.size())));
            const auto margins = window.frameMargins();
            metadata.insert("frameMargins", QJsonArray{margins.left(), margins.top(), margins.right(),
                                                       margins.bottom()});
            addImage(module, title, path, method, metadata);
        }

        QString imagePath(const Module module, const QString &title) const {
            auto slug = title.toLower();
            slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), "-");
            slug.remove(QRegularExpression(QStringLiteral("^-|-$")));
            int number = 1;
            for (const auto &entry : m_entries) {
                if (entry.module == module)
                    ++number;
            }
            return m_output.filePath(QStringLiteral("modules/%1/%2-%3.png")
                                         .arg(moduleId(module))
                                         .arg(number, 2, 10, QLatin1Char('0'))
                                         .arg(slug));
        }

        void addImage(const Module module, const QString &title, const QString &path,
                      const QString &captureMethod, QJsonObject client = {}) {
            QImage image(path);
            requireCapture(!image.isNull(),
                           QStringLiteral("Screenshot operation failed: %1").arg(path));
            const auto sourceSize = image.size();
            // Preserve readable panel sizes without stretching small dialogs.
            constexpr QSize maximumSize(1168, 850);
            if (image.width() > maximumSize.width() || image.height() > maximumSize.height())
                image = image.scaled(maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            image.setDevicePixelRatio(1);
            m_entries.append({module, title, path, captureMethod, sourceSize, std::move(image),
                              std::move(client)});
        }

        struct Entry {
            Module module;
            QString title;
            QString path;
            QString captureMethod;
            QSize sourceSize;
            QImage image;
            QJsonObject client;
        };

        QDir m_output;
        QList<Entry> m_entries;
    };

    template <typename OpenDialog>
    void captureProjectPrompt(Gallery &gallery, MainWindow &owner, const QString &caption,
                              OpenDialog openDialog, bool rememberChoice = false) {
        bool captured = false;
        std::exception_ptr failure;
        QTimer capture;
        QObject::connect(&capture, &QTimer::timeout, &owner, [&] {
            auto *dialog = qobject_cast<MessageDialog *>(QGuiApplication::modalWindow());
            if (!dialog)
                return;
            capture.stop();
            const auto dismiss = qScopeGuard([dialog] { dialog->reject(); });
            try {
                requireCapture(dialog->transientParent() == &owner,
                               QStringLiteral("Unexpected dialog owner for %1").arg(caption));
                if (rememberChoice) {
                    requireCapture(QTest::qWaitForWindowFocused(dialog),
                                   QStringLiteral("Project choice was not focused: %1").arg(caption));
                    auto *check = TestSupport::visibleControl(QAccessible::queryAccessibleInterface(dialog),
                                                              QAccessible::CheckBox);
                    requireCapture(check,
                                   QStringLiteral("Missing choice checkbox for %1").arg(caption));
                    QTest::mouseClick(dialog, Qt::LeftButton, Qt::NoModifier,
                                      dialog->mapFromGlobal(check->rect().center()));
                    requireCapture(dialog->isCheckBoxChecked(),
                                   QStringLiteral("Project choice was not checked: %1").arg(caption));
                }
                gallery.take(*dialog, Module::Workspace, caption);
                captured = true;
            } catch (...) {
                failure = std::current_exception();
            }
        });
        capture.start(10);
        openDialog();
        if (failure)
            std::rethrow_exception(failure);
        requireCapture(captured, QStringLiteral("No dialog was shown for %1").arg(caption));
    }

    void captureMarkerEditors(Gallery &gallery, MainWindow &window) {
        EditTempoDialog tempoDialog(480, 120.0, &window);
        gallery.show(tempoDialog, Module::Tracks, QStringLiteral("Edit tempo"));
        EditTimeSignatureDialog signatureDialog(1, 4, 4, &window);
        gallery.show(signatureDialog, Module::Tracks, QStringLiteral("Edit time signature"));
    }

    void captureProjectWindows(Gallery &gallery, AppContext &process) {
        using AppOptionsGlobal::ProjectWindowMode;
        const QScopedValueRollback choice(process.m_appOptions->general()->projectWindowMode,
                                          ProjectWindowMode::Ask);
        DocumentWindowManager windows(process);
        const auto createProject = [&](const QString &name) -> DocumentWindowManager::Document & {
            auto &entry = windows.createDocument();
            requireCapture(QTest::qWaitForWindowExposed(entry.window.get()),
                           QStringLiteral("Project window was not exposed: %1").arg(name));
            const SingletonRegistry::Scope scope(entry.context->services());
            auto &runtime = *entry.context->m_coreRuntime;
            const auto draft = Automation::DocumentAutomationFacade::newDocumentDraft(true);
            requireCapture(bool(runtime.documents().commitOpenedDocument(
                               {.expected = runtime.documentVersion()}, draft, {}, name, true)),
                           QStringLiteral("Could not prepare project %1").arg(name));
            requireCapture(entry.window->title() == name,
                           QStringLiteral("Project window did not show %1").arg(name));
            return entry;
        };
        auto &lead = createProject(QStringLiteral("Moonlight"));
        auto &window = *lead.window;
        auto *menuBar = window.menuView();
        requireCapture(menuBar, QStringLiteral("Project menu bar is missing"));

        captureProjectPrompt(gallery, window, QStringLiteral("New project - choose a window"),
                             [&] { menuBar->actionNew()->trigger(); });
        const QString score = QStringLiteral("Evening Sketch.dspx");
        captureProjectPrompt(gallery, window, QStringLiteral("Open project - choose a window"),
                             [&] { window.newOrOpenProject(&window, {score}); });
        captureProjectPrompt(
            gallery, window, QStringLiteral("Open multiple projects"),
            [&] {
                window.newOrOpenProject(&window, {score, QStringLiteral("Chorus.dspx")});
            }, true);

        const auto editProject = [](DocumentWindowManager::Document &entry) {
            const SingletonRegistry::Scope scope(entry.context->services());
            auto &runtime = *entry.context->m_coreRuntime;
            const Automation::TrackId track(entry.context->m_appModel->tracks().first()->id());
            requireCapture(
                bool(runtime.project().renameTrack({.expected = runtime.documentVersion()}, track,
                                                   QStringLiteral("Vocals"))),
                QStringLiteral("Could not edit the gallery project"));
        };
        editProject(lead);
        captureProjectPrompt(gallery, window, QStringLiteral("Unsaved project confirmation"),
                             [&] { windows.close(lead, TerminationSavePolicy::Prompt); });
        auto &harmony = createProject(QStringLiteral("Harmony"));
        editProject(harmony);
        captureProjectPrompt(gallery, window, QStringLiteral("Quit with multiple unsaved projects"),
                             [&] {
                                 windows.terminate(TerminationMode::Exit,
                                                   TerminationSavePolicy::Prompt);
                             });

        const auto taskFor = [](const AppContext &context, const QString &title,
                                const QString &message, int progress) {
            const SingletonRegistry::Scope scope(context.services());
            auto task = std::make_unique<GalleryTask>();
            TaskStatus status;
            status.id = task->id();
            status.title = title;
            status.message = message;
            status.progress = progress;
            task->setStatus(status);
            return task;
        };
        const auto rendering = taskFor(*lead.context, QStringLiteral("Render guide audio"),
                                      QStringLiteral("Rendering audio resources"), 45);
        const auto queued = taskFor(*harmony.context, QStringLiteral("Export audio"),
                                    QStringLiteral("Waiting to start"), 0);
        taskManager->addAndStartTask(rendering.get());
        taskManager->addTask(queued.get());
        const auto finish = qScopeGuard([&] {
            rendering->terminate();
            taskManager->wait();
            QCoreApplication::sendPostedEvents(rendering.get(), QEvent::MetaCall);
            taskManager->removeTask(rendering.get());
            taskManager->removeTask(queued.get());
        });
        requireCapture(QTest::qWaitFor([&] { return rendering->started(); }),
                       QStringLiteral("The sample rendering task did not start"));
        TaskWindow tasks(&window);
        tasks.resize(660, 220);
        gallery.show(tasks, Module::Diagnostics, QStringLiteral("Tasks from two projects"));
    }
} // namespace

void ApplicationGuiTests::uiGalleryLayoutGroupsModules() try {
    QTemporaryDir output;
    QVERIFY(output.isValid());

    struct Sample {
        Module module;
        QString title;
        QSize size;
    };

    // Synthetic inputs exercise grouping, wrapping and different aspect ratios;
    // they are not a checklist of production screenshots.
    const QList<Sample> samples{
        {Module::Workspace, QStringLiteral("Wide sample"),    {1500, 700}},
        {Module::Tracks,    QStringLiteral("Another module"), {700, 400} },
        {Module::Workspace, QStringLiteral("Tall sample"),    {600, 1000}},
        {Module::Workspace, QStringLiteral("Small sample"),   {180, 90}  },
        {Module::Workspace, QStringLiteral("Wrap sample A"),  {1500, 700}},
        {Module::Workspace, QStringLiteral("Wrap sample B"),  {1500, 700}},
        {Module::Workspace, QStringLiteral("Wrap sample C"),  {1500, 700}},
    };
    Gallery gallery(output.path());
    for (const auto &sample : samples) {
        const auto path = sample.title + QStringLiteral(".png");
        QImage image(sample.size, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(output.filePath(path)));
        gallery.addReference(sample.module, sample.title, path);
    }
    gallery.writeSheet();
    QFile file(output.filePath("ui-review.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto report = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(report.value("complete").toBool());
    QCOMPARE(report.value("theme").toString(), captureTheme());
    const int sheetWidth = report.value("size").toArray()[0].toInt();
    const int sheetHeight = report.value("size").toArray()[1].toInt();
    QVERIFY(sheetWidth <= 5120);
    const auto rect = [](const QJsonValue &value) {
        const auto a = value.toArray();
        return QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
    };
    QList<QString> remaining;
    for (const auto &sample : samples)
        remaining.append(sample.title);
    int previousBottom = -1;
    int contentRight = 0;
    bool wrapped = false;
    for (const auto &sectionValue : report.value("sections").toArray()) {
        const auto section = sectionValue.toObject();
        const auto heading = rect(section.value("headingRect"));
        QVERIFY(heading.top() > previousBottom);
        const auto images = section.value("images").toArray();
        QVERIFY(!images.isEmpty());
        QList<QRect> occupied;
        for (const auto &imageValue : images) {
            const auto image = imageValue.toObject();
            const auto title = image.value("caption").toString();
            const auto sample = std::find_if(samples.begin(), samples.end(),
                                             [&](const Sample &s) { return s.title == title; });
            QVERIFY(sample != samples.end());
            QVERIFY(remaining.removeOne(title));
            QCOMPARE(section.value("id").toString(), moduleId(sample->module));
            QCOMPARE(section.value("title").toString(), moduleTitle(sample->module));
            const auto path = image.value("file").toString();
            QVERIFY(path.startsWith(QStringLiteral("modules/%1/").arg(moduleId(sample->module))));
            QCOMPARE(QImage(output.filePath(path)).size(), sample->size);
            const auto pixels = rect(image.value("imageRect"));
            const auto caption = rect(image.value("captionRect"));
            const auto expectedSize = sample->size.width() > 1168 || sample->size.height() > 850
                                          ? sample->size.scaled({1168, 850}, Qt::KeepAspectRatio)
                                          : sample->size;
            QCOMPARE(pixels.size(), expectedSize);
            QCOMPARE(caption.width(), qMax(320, expectedSize.width()));
            QVERIFY(pixels.top() > heading.bottom());
            int rowTop = pixels.top();
            int rowImageHeight = pixels.height();
            for (const auto &peerValue : images) {
                const auto peer = peerValue.toObject();
                if (peer.value("row").toInt() != image.value("row").toInt())
                    continue;
                const auto peerPixels = rect(peer.value("imageRect"));
                rowTop = qMin(rowTop, peerPixels.top());
                rowImageHeight = qMax(rowImageHeight, peerPixels.height());
            }
            QCOMPARE(pixels.top(), rowTop + (rowImageHeight - pixels.height()) / 2);
            QCOMPARE(caption.top(), pixels.bottom() + 1 + 12);
            const auto bounds = pixels.united(caption);
            contentRight = qMax(contentRight, bounds.right() + 1);
            QVERIFY(QRect(64, 0, sheetWidth - 128, sheetHeight).contains(bounds));
            for (const auto &other : occupied)
                QVERIFY(!bounds.intersects(other));
            occupied.append(bounds);
            previousBottom = qMax(previousBottom, bounds.bottom());
            wrapped |= image.value("row").toInt() > 0;
        }
        QVERIFY(!QImage(output.filePath(section.value("file").toString())).isNull());
    }
    QVERIFY(remaining.isEmpty());
    QVERIFY(wrapped);
    QCOMPARE(sheetWidth, contentRight + 64);
    QCOMPARE(QImage(output.filePath("ui-review.png")).pixelColor(0, 0),
             QColor(captureTheme() == "dark" ? "#353f50" : "#c4cdd9"));
} catch (const std::exception &error) {

    QFAIL(error.what());
}

void ApplicationGuiTests::uiGalleryCaptureFailuresStopImmediately() {
    QTemporaryDir output;
    QVERIFY(output.isValid());
    Gallery gallery(output.path());
    bool continued = false;
    const auto sequence = [&] {
        gallery.addReference(Module::Workspace, QStringLiteral("Missing"), "missing.png");
        continued = true;
        gallery.writeSheet();
    };
    QVERIFY_EXCEPTION_THROWN(sequence(), std::runtime_error);
    QVERIFY(!continued);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::white);
    QVERIFY(image.save(output.filePath("sample.png")));
    gallery.addReference(Module::Workspace, QStringLiteral("Sample"), "sample.png");
    QVERIFY(QDir(output.path()).mkpath("ui-review.png"));
    QVERIFY_EXCEPTION_THROWN(gallery.writeSheet(), std::runtime_error);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QTemporaryDir blocked;
    QVERIFY(blocked.isValid());
    QFile file(blocked.filePath("modules"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    Gallery failedCapture(blocked.path());
    QVERIFY_EXCEPTION_THROWN(failedCapture.addQuickFrame(image, Module::Workspace,
                                                         QStringLiteral("Cannot save")),
                             std::runtime_error);
    QVERIFY(!QFileInfo::exists(blocked.filePath("ui-review.json")));
}

void ApplicationGuiTests::captureUiGallery() try {
    const auto output = qEnvironmentVariable("LITE_UI_GALLERY");
    if (output.isEmpty())
        QSKIP("Set LITE_UI_GALLERY to generate the UI review artifact");
#ifdef Q_OS_WIN
    using WindowsApplication = QNativeInterface::Private::QWindowsApplication;
    auto *windows = qGuiApp->nativeInterface<WindowsApplication>();
    const auto previous = windows ? windows->windowActivationBehavior()
                                  : WindowsApplication::DefaultActivateWindow;
    const auto restoreActivation = qScopeGuard([windows, previous] {
        if (windows)
            windows->setWindowActivationBehavior(previous);
    });
    // A native popup closes on application deactivation, including during its first frame.
    if (windows)
        windows->setWindowActivationBehavior(WindowsApplication::AlwaysActivateWindow);
#endif
    QVERIFY(QDir().mkpath(output));
    Gallery gallery(output);

    const auto capturePackages = [&gallery](MainWindow &window) {
        const auto label = QCoreApplication::translate("MainMenuViewPrivate", "Manage packages");
        auto *command = TestSupport::findMainMenuCommand(*window.menuView(), label);
        QVERIFY(command && command->isEnabled());
        command->trigger();
        QPointer<PackageManagerDialog> packages;
        QTRY_VERIFY((packages = qobject_cast<PackageManagerDialog *>(QGuiApplication::modalWindow())));
        const auto dismiss = qScopeGuard([&] {
            if (packages)
                packages->close();
        });
        QCOMPARE(packages->transientParent(), &window);
        QTRY_VERIFY(packages->packages()->rowCount() > 0);
        gallery.take(*packages, Module::Packages, QStringLiteral("Installed packages"));
        packages->selectPackage(0);
        QTRY_COMPARE(packages->currentPackageRow(), 0);
        gallery.take(*packages, Module::Packages, QStringLiteral("Package details"));
    };
    const auto profilePath = qEnvironmentVariable("LITE_EDITOR_FRAME_PROFILE");
    const auto pitchProfilePath = qEnvironmentVariable("LITE_EDITOR_PITCH_FRAME_PROFILE");
    const bool profiling = !profilePath.isEmpty() || !pitchProfilePath.isEmpty();
    const auto nativeReference = QStringLiteral("modules/01-workspace/title-bar-native-frame.png");
    const auto framelessReference = QStringLiteral("modules/01-workspace/title-bar-frameless.png");
    if (!profiling && (qEnvironmentVariableIsSet("LITE_SCREENSHOT_DESKTOP_CAPTURE") ||
                       QFileInfo::exists(QDir(output).filePath(nativeReference)))) {
        gallery.addReference(Module::Workspace, QStringLiteral("Main window - system frame"),
                             nativeReference);
        gallery.addReference(Module::Workspace, QStringLiteral("Main window - frameless"),
                             framelessReference);
    }

    if (!profiling)
        captureProjectWindows(gallery, *context);
    TestSupport::MainWindowFixture host(
        TestSupport::MainWindowFixture::MenuPlacement::PlatformDefault, false);
    createLyricSelection(480, true);
    if (QTest::currentTestFailed())
        return;
    host.show();
    if (QTest::currentTestFailed())
        return;
    auto &window = *host.window;
    QTRY_COMPARE(window.rootObject()->size(), QSizeF(window.size()));
    auto *trackEditor = window.findChild<TrackEditorView *>();
    QVERIFY(trackEditor);
    auto *bottom = window.findChild<BottomPanelView *>();
    QVERIFY(bottom);
    auto *editor = bottom->clipEditorView();

    auto &runtime = *context->m_coreRuntime;
    QVERIFY(runtime.documents().saveDocument(commandContext(),
                                              dataRoot.filePath(QStringLiteral("Duet.dspx"))));
    Automation::TrackDraftDto audioTrack;
    audioTrack.name = QStringLiteral("Guide audio");
    const auto track = runtime.project().insertTrack(commandContext(), 1, audioTrack);
    QVERIFY(track);
    Automation::ClipDraftDto audio;
    audio.type = Automation::ClipDraftDto::Type::Audio;
    audio.properties.name = QStringLiteral("Guide waveform");
    audio.properties.start = 960;
    audio.properties.length = 1920;
    audio.properties.clipLen = 1920;
    audio.audioPath = dataRoot.filePath(QStringLiteral("gallery.wav"));
    constexpr int sampleRate = 8000;
    QVector<float> wave(4 * sampleRate);
    for (qsizetype i = 0; i < wave.size(); ++i) {
        const double time = static_cast<double>(i) / sampleRate;
        const double envelope = 0.25 + 0.2 * std::sin(2 * std::numbers::pi * 2 * time);
        wave[i] = static_cast<float>(envelope * std::sin(2 * std::numbers::pi * 220 * time));
    }
    QVERIFY(TestSupport::writeWave(audio.audioPath, wave, 1, sampleRate));
    const auto inserted = runtime.project().insertClips(
        commandContext(),
        {
            {.trackId = Automation::TrackId(track.get().affectedObjects.first().value),
             .clip = audio}
    });
    QVERIFY(inserted);
    auto *audioClip = dynamic_cast<AudioClip *>(
        context->m_appModel->findClipById(inserted.get().affectedObjects.first().value));
    QVERIFY(audioClip);

    const auto audioTrackId = Automation::TrackId(track.get().affectedObjects.first().value);
    QVERIFY(runtime.project().setTrackSolo(commandContext(), trackId, true));
    QVERIFY(runtime.project().setTrackMute(commandContext(), audioTrackId, true));
    QVERIFY(runtime.project().setTrackGain(commandContext(), audioTrackId, -6.0));
    QVERIFY(runtime.project().setTrackPan(commandContext(), audioTrackId, -0.3));
    QVERIFY(runtime.project().setTrackPan(commandContext(), trackId, 0.3));
    QVERIFY(context->m_appModel->tracks().at(0)->control().solo());
    QVERIFY(context->m_appModel->tracks().at(1)->control().mute());

    // The fixture already contains a third track. Give it useful reference
    // notes and resolve every track's color in its final visual order.
    QCOMPARE(context->m_appModel->tracks().size(), 3);
    for (qsizetype index = 0; index < context->m_appModel->tracks().size(); ++index) {
        auto *item = context->m_appModel->tracks().at(index);
        QVERIFY(runtime.project().setTrackColor(commandContext(), Automation::TrackId(item->id()),
                                                static_cast<int>(index)));
    }
    const auto harmonyTrackId = Automation::TrackId(context->m_appModel->tracks().last()->id());
    QVERIFY(runtime.project().renameTrack(commandContext(), harmonyTrackId,
                                          QStringLiteral("Harmony reference")));
    Automation::ClipDraftDto harmony;
    harmony.properties.name = QStringLiteral("Harmony reference");
    harmony.properties.length = harmony.properties.clipLen = 3840;
    for (int index = 0; index < 4; ++index) {
        Automation::NoteDraftDto note;
        note.localStart = 240 + index * 720;
        note.length = 480;
        note.keyIndex = index % 2 == 0 ? 62 : 64;
        note.lyric = QStringLiteral("la");
        note.language = QStringLiteral("eng");
        harmony.notes.append(note);
    }
    QVERIFY(runtime.project().insertClips(commandContext(),
                                          {
                                              {.trackId = harmonyTrackId, .clip = harmony}
    }));
    const auto settings = runtime.settings().getSettings();
    QVERIFY(settings);
    const auto originalAppearance = settings.get().appearance;
    const auto restoreAppearance =
        qScopeGuard([&] { runtime.settings().updateAppearance({}, originalAppearance); });
    auto appearance = originalAppearance;
    appearance.showGhostNotes = true;
    appearance.showTimeLane = true;
    QVERIFY(runtime.settings().updateAppearance({}, appearance));

    // Seed the same model layers used by generated, hand-drawn and anchor data.
    // These deterministic fixture values do not require a live inference service.
    QTRY_VERIFY_WITH_TIMEOUT(taskManager->tasks().isEmpty(), 15000);
    Automation::CurveDraftDto generated;
    Automation::CurveDraftDto handDrawn;
    Automation::CurveDraftDto background;
    generated.localStart = background.localStart = 0;
    handDrawn.localStart = 240;
    for (int tick = 0; tick < 3840; tick += generated.step) {
        const double phase = 2 * std::numbers::pi * tick / 1440.0;
        generated.values.append(static_cast<int>(-36000 + 18000 * std::sin(phase)));
        background.values.append(static_cast<int>(2500 * std::cos(phase * 0.7)));
        if (tick >= 240 && tick < 1200)
            handDrawn.values.append(static_cast<int>(-20000 + 10000 * std::sin(phase * 1.7)));
    }
    Automation::CurveDraftDto anchors;
    anchors.type = Automation::CurveDraftDto::Type::Anchor;
    anchors.nodes = {
        {1440, -52000, AnchorNode::Linear },
        {1980, -14000, AnchorNode::Hermite},
        {2520, -44000, AnchorNode::Hermite},
        {3060, -18000, AnchorNode::None   },
        {3600, -60000, AnchorNode::Linear }
    };
    const auto clipId = Automation::ClipId(singingClip->id());
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Breathiness,
                                                  Param::Edited, {handDrawn, anchors}));
    QCOMPARE(singingClip->params.breathiness.curves(Param::Edited).size(), 2);

    Automation::CurveDraftDto generatedPitch;
    Automation::CurveDraftDto drawnPitch;
    drawnPitch.localStart = 240;
    for (int tick = 0; tick < 3840; tick += generatedPitch.step) {
        const double phase = 2 * std::numbers::pi * tick / 1440.0;
        generatedPitch.values.append(static_cast<int>(6000 + 80 * std::sin(phase)));
        if (tick >= 240 && tick < 1200)
            drawnPitch.values.append(static_cast<int>(6120 + 110 * std::sin(phase * 1.7)));
    }
    Automation::CurveDraftDto pitchAnchors;
    pitchAnchors.type = Automation::CurveDraftDto::Type::Anchor;
    pitchAnchors.nodes = {
        {1440, 5980, AnchorNode::Linear },
        {1980, 6250, AnchorNode::Hermite},
        {2520, 6070, AnchorNode::Hermite},
        {3060, 6400, AnchorNode::None   },
        {3600, 5900, AnchorNode::Linear }
    };
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Pitch,
                                                  Param::Original, {generatedPitch}));
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Pitch,
                                                  Param::Edited, {drawnPitch, pitchAnchors}));
    QCOMPARE(singingClip->params.pitch.curves(Param::Original).size(), 1);
    QCOMPARE(singingClip->params.pitch.curves(Param::Edited).size(), 2);

    // Pitch edits invalidate variance inference. Wait for that work before
    // seeding the generated parameter layer, or inference replaces it with
    // the bundled voicebank's flat defaults while screenshots are being taken.
    QTRY_VERIFY_WITH_TIMEOUT(
        std::all_of(singingClip->pieces().cbegin(), singingClip->pieces().cend(),
                    [](const InferPiece *piece) {
                        return piece->state == QStringLiteral("Acoustic.Awaiting") ||
                               piece->state == QStringLiteral("Ready");
                    }) &&
            taskManager->tasks().isEmpty(),
        15000);
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Breathiness,
                                                  Param::Original, {generated}));
    QVERIFY(runtime.parameters().replaceParameter(commandContext(), clipId, ParamInfo::Tension,
                                                  Param::Original, {background}));
    const auto verifyGeneratedParameters = [&] {
        const auto &curves = singingClip->params.breathiness.curves(Param::Original);
        QCOMPARE(curves.size(), 1);
        const auto *curve = dynamic_cast<const DrawCurve *>(curves.first());
        QVERIFY(curve);
        QCOMPARE(curve->values(), generated.values);
        QVERIFY(*std::max_element(curve->values().cbegin(), curve->values().cend()) -
                    *std::min_element(curve->values().cbegin(), curve->values().cend()) >
                30000);
    };

    if (profiling) {
        QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
        constexpr int noteCount = 1536, spacing = 30;
        constexpr int clipLength = noteCount * spacing;
        Automation::ClipDraftDto dense;
        dense.type = Automation::ClipDraftDto::Type::Singing;
        dense.properties.name = QStringLiteral("Keyboard and pitch");
        dense.properties.length = dense.properties.clipLen = clipLength;
        dense.notes.reserve(noteCount);
        for (int index = 0; index < noteCount; ++index) {
            Automation::NoteDraftDto note;
            note.localStart = index * spacing;
            note.length = spacing - 3;
            note.keyIndex = 48 + index % 24;
            note.lyric = index % 2 ? QStringLiteral("la") : QStringLiteral("na");
            note.language = QStringLiteral("eng");
            dense.notes.append(note);
        }
        Automation::TrackDraftDto track;
        track.clips.append(std::move(dense));
        const auto trackIndex = context->m_appModel->tracks().size();
        QVERIFY(runtime.project().insertTrack(commandContext(), trackIndex, track));
        const auto &clips = context->m_appModel->tracks().last()->clips();
        QCOMPARE(clips.count(), 1);
        auto *clip = qobject_cast<SingingClip *>(*clips.begin());
        QVERIFY(clip);
        QCOMPARE(clip->notes().count(), noteCount);
        QVERIFY(window.setEditorPanelVisibility(false, true));
        editor->onActiveClipChanged(clip->id());
        QVERIFY(editor->setRegionVisibility(true, false));
        auto *canvas = editor->findChild<PianoRollCanvasItem *>();
        QTRY_VERIFY(canvas && canvas->isVisible());
        auto *surface = canvas->window();
        QVERIFY(surface && surface->isVisible());
        std::unique_ptr<QQuickWindow> nativeWindow;
        if (qEnvironmentVariableIntValue("LITE_EDITOR_FRAME_PROFILE_NATIVE_WINDOW")) {
            nativeWindow = std::make_unique<QQuickWindow>();
            nativeWindow->setTitle(QStringLiteral("Editor frame profile"));
            nativeWindow->setScreen(surface->screen());
            nativeWindow->setFlags(Qt::Window | Qt::FramelessWindowHint);
            const auto size = canvas->size();
            nativeWindow->setGeometry(QRect(canvas->mapToGlobal(QPointF()).toPoint(),
                                            size.toSize()));
            canvas = new PianoRollCanvasItem(nativeWindow->contentItem());
            canvas->setSize(size);
            canvas->setCanvasFont(QGuiApplication::font());
            canvas->setDataContext(clip);
            canvas->setTrackColorIndex(context->m_appModel->tracks().last()->colorIndex());
            window.hide();
            nativeWindow->show();
            QVERIFY(QTest::qWaitForWindowExposed(nativeWindow.get()));
            nativeWindow->requestActivate();
        }
        QVERIFY(canvas->accessibleLabel().contains(clip->name()));
        const auto surfaceType = QStringLiteral("QQuickWindow");
        if (!profilePath.isEmpty()) {
            recordEditorFrameProfile(*canvas, profilePath, clipLength,
                                     {{"notes", noteCount}, {"surface", surfaceType}});
        }
        if (!pitchProfilePath.isEmpty()) {
            Automation::CurveDraftDto contour;
            for (int tick = 0; tick < clipLength; tick += contour.step) {
                const auto phase = 2 * std::numbers::pi * tick / 1440.0;
                contour.values.append(qRound(6000 + 420 * std::sin(phase) +
                                             36 * std::sin(13 * phase)));
            }
            Automation::CurveDraftDto guide;
            guide.type = Automation::CurveDraftDto::Type::Anchor;
            for (int tick = 0; tick < clipLength; tick += 240)
                guide.nodes.append({tick, contour.values.at(tick / contour.step) + 50,
                                    AnchorNode::Hermite});
            const auto denseId = Automation::ClipId(clip->id());
            QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                          ParamInfo::Pitch, Param::Original,
                                                          {contour}));
            QVERIFY(runtime.parameters().replaceParameter(commandContext(), denseId,
                                                          ParamInfo::Pitch, Param::Edited,
                                                          {guide}));
            canvas->setEditMode(ClipEditorGlobal::DrawPitch);
            recordEditorFrameProfile(*canvas, pitchProfilePath, clipLength,
                                     {{"notes", noteCount}, {"surface", surfaceType},
                                      {"pitchSamples", contour.values.size()},
                                      {"anchorNodes", guide.nodes.size()}});
        }
        return;
    }

    QVERIFY(window.setEditorPanelVisibility(true, false));
    const auto laneActions = {"actionTimeLane", "actionTempoLane", "actionTimeSignatureLane"};
    for (const auto *name : laneActions) {
        auto *action = window.findChild<QAction *>(name);
        QVERIFY(action);
        if (action->isChecked())
            action->trigger();
        QVERIFY(!action->isChecked());
    }
    auto *trackCanvas = trackEditor->canvas();
    QVERIFY(trackCanvas);
    auto *trackSurface = trackCanvas->window();
    auto *trackContent = trackEditor->quickContent();
    QVERIFY(trackSurface && trackContent && trackEditor->panelVisible());
    QVERIFY(trackEditor->setViewScale(1.0, 1.0));
    trackCanvas->setScrollOffset({});
    QVERIFY(runtime.windowId());
    const Automation::GuiDocumentCommandContext workspaceContext{
        .documentId = runtime.documentVersion().documentId,
        .windowId = *runtime.windowId(),
    };
    auto &editorState = runtime.facade();
    const auto restoreArrangementSelection = [&] {
        return editorState.clearTrackPanelSelection(workspaceContext, true, true, false) &&
               editorState.setSelectedNotes(workspaceContext, clipId, {});
    };
    QVERIFY(restoreArrangementSelection());
    const auto takeTracks = [&](const QString &title) {
        WindowChromeCapture::movePointerAway(*trackSurface);
        const auto bars = trackCanvas->findChildren<EditorScrollBar *>();
        QTRY_VERIFY_WITH_TIMEOUT(std::all_of(bars.cbegin(), bars.cend(), [](const auto *bar) {
            return !bar->isVisible() || bar->handleHasFaded();
        }), 6000);
        QCOMPARE(trackCanvas->scrollOffset(), QPointF());
        QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
        QCOMPARE(appStatus->selectedTrackIndex.get(), -1);
        QVERIFY(appStatus->selectedClips.get().isEmpty());
        QSignalSpy submitted(trackCanvas, &EditorCanvasItem::frameSubmitted);
        trackCanvas->requestFrame();
        QTRY_VERIFY(!submitted.isEmpty());
        gallery.takeQuick(*trackSurface, Module::Tracks, title,
                          trackContent->mapRectToScene(trackContent->boundingRect()));
    };
    takeTracks(QStringLiteral("Track arrangement"));
    if (QTest::currentTestFailed())
        return;
    {
        auto *hints = QGuiApplication::styleHints();
        const int blink = hints->cursorFlashTime();
        hints->setCursorFlashTime(0);
        const auto restoreBlink = qScopeGuard([&] { hints->setCursorFlashTime(blink); });
        openClipTitle(*trackCanvas, *audioClip);
        if (QTest::currentTestFailed())
            return;
        auto *field = trackCanvas->findChild<QQuickItem *>(QStringLiteral("inlineEditTextField"));
        QTRY_VERIFY(field && field->isVisible() && field->hasActiveFocus());
        QCOMPARE(field->property("text").toString(), audioClip->name());
        // Keep the arrangement selection stable while capturing the rename field.
        // A normal double-click also selects the audio clip on its first press.
        QVERIFY(restoreArrangementSelection());
        QCOMPARE(field->property("selectedText").toString(), audioClip->name());
        takeTracks(QStringLiteral("Rename a clip in place"));
        if (QTest::currentTestFailed())
            return;
        trackCanvas->cancelClipTitleEditing();
        QTRY_VERIFY(!field->isVisible());
    }

    auto *projectTitle = window.titleBar()->titleComboBox();
    QVERIFY(projectTitle && projectTitle->rootObject() && projectTitle->popupWindow());
    window.raise();
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    projectTitle->showPopup();
    auto *projectPopup = projectTitle->popupWindow();
    QVERIFY(QTest::qWaitForWindowExposed(projectPopup));
    gallery.takeQuick(*projectPopup, Module::Workspace, QStringLiteral("Project switcher"));
    projectTitle->hidePopup();
    QTRY_VERIFY(!projectPopup->isVisible());
    for (const auto *name : laneActions) {
        auto *action = window.findChild<QAction *>(name);
        QVERIFY(action);
        if (!action->isChecked())
            action->trigger();
    }
    auto *trackTimeLane = trackEditor->findChild<InfoLaneItem *>(QStringLiteral("timeAxisLaneView"));
    QTRY_VERIFY(trackTimeLane && trackTimeLane->isVisible());
    takeTracks(QStringLiteral("Time, tempo and time signature lanes"));
    if (QTest::currentTestFailed())
        return;
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QCOMPARE(appStatus->activeClipId.get(), singingClip->id());
    QCOMPARE(appStatus->selectedTrackIndex.get(), -1);
    QVERIFY(appStatus->selectedClips.get().isEmpty());
    QTRY_VERIFY(editor->hasActiveSingingClip());
    QVERIFY(editor->setRegionVisibility(true, true));
    QVERIFY(editor->setParameterForeground(ParamInfo::Breathiness));
    QVERIFY(editor->setParameterBackground(ParamInfo::Tension));
    auto *pianoCanvas = editor->findChild<PianoRollCanvasItem *>();
    QVERIFY(pianoCanvas);
    auto *pianoTimeItem = editor->findChild<InfoLaneItem *>(QStringLiteral("pianoRollTimeLane"));
    QTRY_VERIFY(pianoTimeItem && pianoTimeItem->isVisible());
    QTRY_VERIFY(pianoCanvas && pianoCanvas->isVisible());
    const auto takeQuickItem = [&](QQuickItem &item, Module module, const QString &caption) {
        auto *surface = item.window();
        QVERIFY(surface && surface->isVisible() && item.isVisible());
        gallery.takeQuick(*surface, module, caption, item.mapRectToScene(item.boundingRect()));
    };
    const auto takeEditor = [&](Module module, const QString &caption) {
        auto *item = bottom->quickContent();
        QVERIFY(item);
        takeQuickItem(*item, module, caption);
    };
    const auto framePitchCurves = [&] {
        // Settle panel resizing before centering. Otherwise a small desktop can
        // leave the upper pitch anchors outside the resized piano viewport.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QTest::qWait(100);
        if (!window.centerPianoRollAt(1440, 61.5) || !editor->setPitchViewport(61.5, 1.0))
            return false;
        const auto span = pianoCanvas->topKeyIndex() - pianoCanvas->bottomKeyIndex();
        if (span < 8.0 && !editor->setPitchViewport(61.5, std::max(0.1, span / 8.0)))
            return false;
        qInfo() << "Gallery pitch viewport:" << pianoCanvas->bottomKeyIndex()
                << pianoCanvas->topKeyIndex();
        return pianoCanvas->bottomKeyIndex() <= 58.5 && pianoCanvas->topKeyIndex() >= 64.5;
    };
    QVERIFY(framePitchCurves());
    window.requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
    gallery.take(window, Module::Workspace, QStringLiteral("Editing workspace"),
                 Gallery::Capture::WindowsVisibleFrame);
    auto *timecode = window.findChild<TimeComboBox *>(QStringLiteral("elTime"));
    QVERIFY(timecode);
    {
        auto *readout = TransportInput::readout(timecode);
        QVERIFY(readout && readout->isVisible());
        QCOMPARE(readout->window(), &window);
        auto *popup = timecode->findChild<TimecodePopup *>();
        QVERIFY(popup);
        const auto position = playbackController->position();
        const auto restore = qScopeGuard([&] {
            popup->close();
            playbackController->setPosition(position);
        });
        playbackController->setPosition(1200);
        window.requestActivate();
        QTRY_COMPARE(QGuiApplication::focusWindow(), &window);
        TransportInput::click(timecode, Qt::RightButton);
        QTRY_VERIFY(popup->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(popup));
        QCOMPARE(popup->transientParent(), &window);
        gallery.takeQuick(*popup, Module::Workspace, QStringLiteral("Timecode popup"));
    }
    QVERIFY(window.setEditorPanelVisibility(false, true));
    QVERIFY(window.focusEditorRegion(EditorViewGlobal::Region::PianoRoll));
    QVERIFY(framePitchCurves());
    auto *parameters = editor->findChild<ParamEditorView *>();
    QVERIFY(parameters);
    auto *parameterCanvas = parameters->canvasItem();
    QVERIFY(parameterCanvas);
    auto *parameterPrompt = ParameterInputs::find(parameterCanvas, "speakerMixEmptyState");
    QVERIFY(parameterPrompt);
    QTRY_VERIFY(!parameterPrompt->isVisible());
    parameterCanvas->setForegroundBaseCurveVisible(true);
    parameterCanvas->setBackgroundBaseCurveVisible(true);
    // Representative tools for Final, Draw and Anchor display styles. Other
    // tools share those static appearances and do not need duplicate pictures.
    const std::pair<EditorViewGlobal::PianoRollEditMode, const char *> pianoStyles[] = {
        {EditorViewGlobal::Select,          "Piano roll - notes"},
        {EditorViewGlobal::DrawPitch,       "Pitch - draw"      },
        {EditorViewGlobal::EditPitchAnchor, "Pitch - anchor"    },
    };
    for (const auto &[mode, caption] : pianoStyles) {
        QVERIFY(editor->setEditMode(mode));
        QVERIFY(editor->setParameterEditMode(mode == EditorViewGlobal::EditPitchAnchor
                                                 ? EditorViewGlobal::ParameterEditMode::Anchor
                                                 : EditorViewGlobal::ParameterEditMode::Draw));
        QCOMPARE(editor->viewState().editMode, mode);
        verifyGeneratedParameters();
        if (QTest::currentTestFailed())
            return;
        takeEditor(Module::Notes, QString::fromLatin1(caption));
    }
    // Shape and Scale share the range/shoulder/percentage overlay. Show one
    // alongside pitch modulation instead of duplicating every armed tool.
    QVERIFY(editor->setEditMode(EditorViewGlobal::ModulatePitch));
    QVERIFY(editor->setParameterEditMode(EditorViewGlobal::ParameterEditMode::Scale));
    const auto selectTransformRange = [](QQuickItem &viewport, QPoint start, QPoint end) {
        QVERIFY(viewport.contains(start) && viewport.contains(end));
        auto *surface = viewport.window();
        QVERIFY(surface && surface->isVisible());
        const auto before = captureQuickViewport(*surface, viewport);
        QVERIFY(!before.isNull());
        const auto first = viewport.mapToScene(start).toPoint();
        const auto last = viewport.mapToScene(end).toPoint();
        // Enter the canvas before taking the grab so Quick delivers its matching hover leave.
        QTest::mouseMove(surface, first);
        QTest::mousePress(surface, Qt::LeftButton, {}, first);
        QMouseEvent move(QEvent::MouseMove, QPointF(last), viewport.mapToGlobal(end),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(surface, &move);
        QTest::mouseRelease(surface, Qt::LeftButton, {}, last);
        const auto transformed = [&] {
            const auto frame = captureQuickViewport(*surface, viewport);
            return !frame.isNull() && before != frame;
        };
        QTRY_VERIFY(transformed());
    };
    selectTransformRange(*pianoCanvas, pianoPoint(*pianoCanvas, 480, 60),
                         pianoPoint(*pianoCanvas, 1080, 60));
    if (QTest::currentTestFailed())
        return;
    const auto *layer = parameterCanvas->foregroundLayer();
    QVERIFY(layer);
    const auto parameterPoint = [&](int tick) {
        const auto visible = parameterCanvas->visibleRect();
        const auto ratio = (tick - parameterCanvas->startTick()) /
                           (parameterCanvas->endTick() - parameterCanvas->startTick());
        return QPointF(ratio * visible.width(), layer->sceneYForValue(-40000) - visible.top())
            .toPoint();
    };
    selectTransformRange(*parameterCanvas, parameterPoint(480),
                         parameterPoint(1080));
    if (QTest::currentTestFailed())
        return;
    takeEditor(Module::Notes, QStringLiteral("Pitch and parameter transform ranges"));
    QVERIFY(editor->setEditMode(EditorViewGlobal::Select));
    {
        const auto *note = *singingClip->notes().begin();
        const auto point = pianoPoint(*pianoCanvas, note->localStart() + note->length() / 2.0,
                                      note->keyIndex());
        QVERIFY(pianoCanvas->contains(point));
        auto *surface = pianoCanvas->window();
        QVERIFY(surface && pianoCanvas->isVisible());
        QContextMenuEvent event(QContextMenuEvent::Mouse,
                                pianoCanvas->mapToScene(point).toPoint(),
                                pianoCanvas->mapToGlobal(point).toPoint());
        QApplication::sendEvent(surface, &event);
        const auto closeMenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        QQuickItem *menu = nullptr;
        QTRY_VERIFY((menu = TestSupport::editorContextMenu()));
        auto *language = TestSupport::editorContextAction(
            *menu, PianoRollContextMenuController::tr("Language"));
        QVERIFY(language && language->isEnabled());
        const auto closeSubmenu = qScopeGuard(TestSupport::dismissEditorContextMenu);
        auto *rootWindow = menu->window();
        QTest::mouseMove(rootWindow, TestSupport::quickCenter(language));
        QTRY_VERIFY(language->property("highlighted").toBool());
        QTest::keyClick(rootWindow, Qt::Key_Right);
        auto *submenu = language->property("subMenu").value<QObject *>();
        QQuickWindow *submenuWindow = nullptr;
        QTRY_VERIFY((submenuWindow = TestSupport::openedPopupWindow(submenu)));
        gallery.takeQuick(*submenuWindow, Module::Notes, QStringLiteral("Note language menu"));
    }
    QVERIFY(editor->setParameterEditMode(EditorViewGlobal::ParameterEditMode::Anchor));
    QVERIFY(editorState.setActiveClip(workspaceContext, Automation::ClipId(audioClip->id())));
    auto *audioCanvas = editor->findChild<AudioCanvasItem *>();
    QTRY_VERIFY(audioCanvas && audioCanvas->isVisible());
    takeEditor(Module::Audio, QStringLiteral("Audio waveform"));
    QVERIFY(editorState.setActiveClip(workspaceContext, clipId));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("MixConsole")));
    takeEditor(Module::Mixing, QStringLiteral("Mix console"));

    emit bottom->detachRequested();
    auto *detached = window.detachedPanelWindow();
    QVERIFY(detached && detached->isVisible());
    const auto workArea = detached->screen()->availableGeometry().adjusted(8, 8, -8, -8);
    const auto detachedSize = QSize(1280, detached->height()).boundedTo(workArea.size());
    detached->resize(detachedSize);
    detached->setFramePosition(detached->framePosition() + workArea.center()
                               - detached->frameGeometry().center());
    QTRY_COMPARE(detached->rootObject()->size(), QSizeF(detached->size()));
    WindowChromeCapture::movePointerAway(*detached);
    const auto highlightedMenu = [&] {
        const auto *entry =
            TestSupport::findQuickItem(detached->menuView()->quickStrip(), [](auto *item) {
                return item->isVisible() && item->property("highlighted").toBool();
            });
        return entry ? QStringList{entry->property("text").toString()} : QStringList{};
    };
    QTRY_COMPARE(highlightedMenu(), QStringList{});
    gallery.take(*detached, Module::Mixing, QStringLiteral("Detached mix console"));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(framePitchCurves());
    gallery.take(*detached, Module::Notes, QStringLiteral("Detached piano roll and parameters"));
    detached->close();
    QVERIFY(!detached->isVisible());
    QVERIFY(window.setEditorPanelVisibility(true, true));

    auto *controls = &window;
    LogWindow log(controls);
    log.show();
    log.requestActivate();
    QVERIFY(QTest::qWaitForWindowExposed(&log));
    auto *logTable = log.rootObject()->findChild<QQuickItem *>(QStringLiteral("logTableView"));
    auto *messages = log.rootObject()->property("messages").value<QAbstractItemModel *>();
    QVERIFY(logTable && messages);
    QTRY_VERIFY(messages->rowCount() > 0 &&
                logTable->property("bottomRow").toInt() == messages->rowCount() - 1);
    gallery.take(log, Module::Diagnostics, QStringLiteral("Log viewer"));
    log.hide();
    {
        window.openAppOptions(AppOptionsGlobal::General);
        QPointer<AppOptionsDialog> panel;
        QTRY_VERIFY((panel = qobject_cast<AppOptionsDialog *>(QGuiApplication::modalWindow())));
        const auto dismiss = qScopeGuard([&] {
            if (panel)
                panel->close();
        });
        for (int page = 0; page < panel->pageNames().size(); ++page) {
            panel->setCurrentPage(page);
            gallery.take(*panel, Module::Settings, panel->pageNames().at(page));
            if (page == AppOptionsGlobal::Midi - 1) {
                auto *keyboard = TestSupport::settingsItem(panel->bodyItem(),
                                                           QStringLiteral("midiPreviewKeyboard"));
                QVERIFY(keyboard);
                TestSupport::revealSetting(*panel, keyboard);
                if (QTest::currentTestFailed())
                    return;
                gallery.takeQuick(*panel, Module::Settings, QStringLiteral("MIDI preview keyboard"),
                                  keyboard->mapRectToScene(keyboard->boundingRect()));
            }
        }
        panel->selectOption(AppOptionsGlobal::Automation);
        auto *toolset = TestSupport::settingsItem(panel->bodyItem(),
                                                  QStringLiteral("automationOpenToolsetButton"));
        QVERIFY(toolset && toolset->isEnabled());
        TestSupport::clickSetting(*panel, toolset);
        auto *back = TestSupport::settingsItem(panel->bodyItem(),
                                               QStringLiteral("automationCloseToolsetButton"));
        QTRY_VERIFY(back && back->isVisible() && back->isEnabled());
        gallery.take(*panel, Module::Settings, QStringLiteral("Automation custom toolset"));
    }

    {
        AboutDialog about(controls);
        gallery.show(about, Module::Workspace, QStringLiteral("About"));
    }
    capturePackages(window);
    if (QTest::currentTestFailed())
        return;
    {
        AudioExportDialog simpleExport(controls);
        gallery.show(simpleExport, Module::Audio, QStringLiteral("Export audio - simple"));
    }
    {
        AudioExportDialog advancedExport(AudioExportDialog::Variant::Advanced, controls);
        gallery.show(advancedExport, Module::Audio, QStringLiteral("Export audio - advanced"));
    }
    Audio::AudioExporter exporter(nullptr);
    const auto captureExportProgress = [&](Audio::Internal::AudioExportProgressDialog &dialog,
                                           const QString &title) {
        dialog.show();
        const auto hide = qScopeGuard([&] { dialog.hide(); });
        dialog.requestActivate();
        auto *indicator = TestSupport::findQuickItem(dialog.formItem(), [](const QQuickItem *item) {
            return item->objectName() == QStringLiteral("audioExportProgress");
        });
        QVERIFY(indicator);
        QTRY_COMPARE(indicator->property("paintedValue").toReal(), dialog.progress());
        gallery.take(dialog, Module::Audio, title);
    };
    {
        Audio::Internal::AudioExportProgressDialog running(&exporter, controls);
        emit exporter.progressChanged(0.45, -1);
        captureExportProgress(running, QStringLiteral("Export audio - progress"));
    }
    {
        Audio::Internal::AudioExportProgressDialog completed(&exporter, controls);
        completed.showSuccess({QStringLiteral("project.wav")});
        captureExportProgress(completed, QStringLiteral("Export audio - completed"));
    }
    Audio::Internal::AudioExportProgressDialog failedExport(&exporter, controls);
    failedExport.showFailure(Audio::AudioExporter::tr("Cannot open file for writing: %1")
                                 .arg(QStringLiteral("Duet.wav")));
    captureExportProgress(failedExport, QStringLiteral("Export audio - failed"));

    const QList<MidiImportTrackInfo> midiTracks{
        {.name = "Lead",
         .rangeText = QStringLiteral("C4 - E4"),
         .noteCount = 3,
         .lyrics = {"la", "la", "la"},
         .selectedByDefault = true}
    };
    {
        ProjectImportConfigDialog projectImport(controls);
        projectImport.setPage(new MidiConfigPage(midiTracks));
        gallery.show(projectImport, Module::Audio, QStringLiteral("Project import - MIDI options"));
    }
    {
        ProjectImportConfigDialog converter(controls);
        converter.setTitle(QCoreApplication::translate("MidiLoadSession", "Configure MIDI Import"));
        converter.setPage(new MidiConfigPage(midiTracks), {720, 480});
        gallery.show(converter, Module::Audio, QStringLiteral("MIDI converter"));
    }
    MidiBatchImportDialog batchImport("UTF-8", controls);
    gallery.show(batchImport, Module::Audio, QStringLiteral("Batch MIDI import"));
    ExtractPitchParamDialog pitchSource({audioClip});
    gallery.show(pitchSource, Module::Audio, QStringLiteral("Extract pitch - source selection"));
    ResourceCheckDialog resources({}, {audioClip->id()}, controls);
    resources.resize(1100, 600);
    gallery.show(resources, Module::Packages, QStringLiteral("Audio resource check"));

    captureMarkerEditors(gallery, window);
    QuantizeDialog quantize(controls);
    gallery.show(quantize, Module::Notes, QStringLiteral("Quantize notes"));
    {
        SearchDialog search(singingClip, controls);
        auto *form = search.formItem();
        QVERIFY(form);
        auto *query = form->findChild<QQuickItem *>(QStringLiteral("searchQuery"));
        QVERIFY(query && query->setProperty("text", TestSupport::fixtureLyric()));
        QTRY_VERIFY(!search.matches().isEmpty());
        auto *results = form->findChild<QQuickItem *>(QStringLiteral("searchResults"));
        QVERIFY(results);
        const auto tabFocus = QGuiApplication::styleHints()->tabFocusBehavior();
        auto *target = tabFocus != Qt::TabFocusAllControls && (tabFocus & Qt::TabFocusTextControls)
                           ? query : results;
        search.show();
        search.requestActivate();
        QVERIFY(QTest::qWaitForWindowFocused(&search));
        target->forceActiveFocus(Qt::OtherFocusReason);
        QTRY_VERIFY(target->hasActiveFocus());
        gallery.take(search, Module::Lyrics, QStringLiteral("Search lyrics"));
    }
    QList<Note *> notes;
    for (auto *note : singingClip->notes())
        notes.append(note);
    QVERIFY(!notes.isEmpty());
    PhonemeEditorDialog phonemes(notes.first(), controls);
    gallery.show(phonemes, Module::Lyrics, QStringLiteral("Edit phonemes"));
    {
        const QScopedValueRollback showText(appOptions->fillLyric()->baseVisible, true);
        const QScopedValueRollback showPreview(appOptions->fillLyric()->extVisible, false);
        LyricDialog lyrics(singingClip, notes, singingClip->singerIdentifier(),
                           std::make_shared<FillLyric::LyricLanguageContext>(
                               QStringList{TestSupport::fixtureLanguage()},
                               TestSupport::fixtureLanguage(), QString()),
                           controls);
        lyrics.resize(lyricCaptureSize);
        lyrics.show();
        lyrics.requestActivate();
        auto *base = lyrics.findChild<FillLyric::LyricInputItem *>();
        auto *preview = lyrics.findChild<FillLyric::LyricPreviewItem *>();
        QVERIFY(base && preview);
        base->setLyricText(QStringLiteral("la la la"));
        sizeLyricDialogForCapture(lyrics);
        QVERIFY(!preview->isVisible());
        gallery.take(lyrics, Module::Lyrics, QStringLiteral("Fill lyrics"));

        activateLyricGalleryButton(base, QStringLiteral("lyricTogglePreview"));
        sizeLyricDialogForCapture(lyrics);
        QTRY_VERIFY(preview->isVisible() && !preview->size().isEmpty() &&
                    !preview->cellLists().isEmpty());
        gallery.take(lyrics, Module::Lyrics, QStringLiteral("Fill lyrics - preview"));
        auto *form = lyrics.formItem();
        QVERIFY(form);
        const QStringList titles{LyricDialog::tr("Splitter"), LyricDialog::tr("Tagger"),
                                 LyricDialog::tr("Test"), LyricDialog::tr("Help")};
        for (int index = 0; index < titles.size(); ++index) {
            const auto &title = titles.at(index);
            selectLyricGalleryTab(lyrics, index + 1, title);
            if (title == LyricDialog::tr("Test")) {
                auto *test = TestSupport::lyricRuleControl(form, QStringLiteral("RuleTestTab"));
                QVERIFY(test);
                auto *input = LyricInput::item(test, QStringLiteral("testInputEdit"));
                auto *split = LyricInput::item(test, QStringLiteral("testSplitOutput"));
                auto *tags = LyricInput::item(test, QStringLiteral("testTagOutput"));
                QVERIFY(input && split && tags);
                QVERIFY(input->setProperty("text", QStringLiteral("la la la")));
                activateLyricGalleryButton(test, QStringLiteral("runLyricRuleTest"));
                QTRY_VERIFY(!split->property("text").toString().isEmpty() &&
                            !tags->property("text").toString().isEmpty());
            }
            gallery.take(lyrics, Module::Lyrics,
                         QStringLiteral("Fill lyrics - %1").arg(title));
        }
    }
    SingerInfo singer({QStringLiteral("mix-test"), QStringLiteral("gallery"), QVersionNumber(1, 0)},
                      QStringLiteral("Demo voice"),
                      {SpeakerInfo(QStringLiteral("bright"), QStringLiteral("Bright")),
                       SpeakerInfo(QStringLiteral("warm"), QStringLiteral("Warm"))});
    SingerCapabilitySummary capability;
    capability.acousticParameters =
        QStringList{QStringLiteral("breathiness"), QStringLiteral("tension")};
    singer.setCapability(capability);
    // Use the same two-speaker data as the dynamic-mix interaction tests rather
    // than capturing an unavailable-state placeholder under an editor caption.
    const SpeakerInfo bright(QStringLiteral("bright"), QStringLiteral("Bright"));
    const SpeakerInfo warm(QStringLiteral("warm"), QStringLiteral("Warm"));
    SpeakerMixModel::SpeakerMixData mix;
    mix.mode = SpeakerMixModel::SingerSourceMode::FixedMix;
    mix.sources = {{bright}, {warm}};
    mix.fixedWeights = {0.5};
    QVERIFY(runtime.parameters().applyClipSpeakerMix(
        commandContext(), Automation::ClipId(singingClip->id()), singer, bright, mix));
    QVERIFY(window.showBottomPanelPage(QStringLiteral("ClipEditor")));
    QVERIFY(window.setEditorPanelVisibility(false, true));
    editor->onActiveClipChanged(singingClip->id());
    QVERIFY(!paramUtils->isSupportedBySinger(ParamInfo::MouthOpening, singingClip->singerInfo()));
    QVERIFY(editor->setParameterForeground(ParamInfo::MouthOpening));
    QTRY_VERIFY(parameterPrompt->isVisible());
    auto *parameterPane = parameters->quickContent();
    takeQuickItem(*parameterPane, Module::Notes, QStringLiteral("Unsupported parameter"));
    QVERIFY(editor->setParameterForeground(ParamInfo::SpeakerMix));
    QTRY_VERIFY(parameterPrompt->isVisible());
    takeQuickItem(*parameterPane, Module::Mixing,
                  QStringLiteral("Enable dynamic speaker mix"));
    auto *enableDynamicMix =
        ParameterInputs::find(parameterPrompt, "parameterEmptyStateAction");
    QVERIFY(enableDynamicMix && enableDynamicMix->isVisible() && enableDynamicMix->isEnabled());
    auto *mixSurface = enableDynamicMix->window();
    QVERIFY(mixSurface && mixSurface->isVisible());
    mixSurface->requestActivate();
    QTRY_COMPARE(QGuiApplication::focusWindow(), mixSurface);
    QTest::mouseClick(mixSurface, Qt::LeftButton, {}, TestSupport::quickCenter(enableDynamicMix));
    QTRY_VERIFY(!parameterPrompt->isVisible());
    QCOMPARE(singingClip->speakerMixData().mode, SpeakerMixModel::SingerSourceMode::DynamicMix);
    mix = singingClip->speakerMixData();
    mix.dynamicKeyframes = {
        {0,   {0.5} },
        {480, {0.25}},
        {960, {0.75}}
    };
    QVERIFY(
        runtime.parameters().applyClipSpeakerMix(commandContext(), clipId, singer, bright, mix));
    takeQuickItem(*parameterPane, Module::Mixing, QStringLiteral("Dynamic speaker mix"));
    SpeakerMixDialog speakerMix(singer, {}, controls);
    gallery.show(speakerMix, Module::Mixing, QStringLiteral("Speaker mix"));

    MessageDialog cleanup(QStringLiteral("Clean Up Cache"),
                          QStringLiteral("This will delete 3 cache files not used by the current "
                                         "project. Files used by undo history and current playback "
                                         "will be kept."),
                          controls);
    cleanup.addButton(QStringLiteral("Cancel"), 0, QDialogButtonBox::RejectRole);
    cleanup.addAccentButton(QStringLiteral("Clean Up"), 1, QDialogButtonBox::AcceptRole);
    gallery.show(cleanup, Module::Settings, QStringLiteral("Clean up cache confirmation"));
    TaskDialog task(nullptr, true, true, controls);
    task.setHeading(QStringLiteral("Processing project"));
    task.setDescription(QStringLiteral("Preparing audio resources"));
    task.setProgressRange(0, 100);
    task.setProgressValue(45);
    gallery.show(task, Module::Diagnostics, QStringLiteral("Task progress"));
    RestartDialog restart(QStringLiteral("Restart the editor to apply the settings."), true, controls);
    gallery.show(restart, Module::Settings, QStringLiteral("Restart prompt"));
    gallery.writeSheet();
} catch (const std::exception &error) {

    QFAIL(error.what());
}
