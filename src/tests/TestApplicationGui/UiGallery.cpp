#include "UiGallery.h"
#include "Utils/WindowChromeCapture.h"
#include "../TestSupport/QuickItems.h"
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QtTest/QTest>
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace UiGallery {
    namespace {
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
    }

    void requireCapture(bool success, const QString &message) {
        if (!success)
            throw std::runtime_error(message.toStdString());
    }

    Gallery::Gallery(const QString &outputDirectory) : m_output(outputDirectory) {
    }

    void Gallery::addReference(const Module module, const QString &title, const QString &name) {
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

    void Gallery::show(QQuickWindow &window, Module module, const QString &title) {
        const auto hide = qScopeGuard([&] { window.hide(); });
        captureWindow(window, module, title, Capture::NativeWindow, true);
    }

    void Gallery::take(QQuickWindow &window, Module module, const QString &title, Capture capture) {
        captureWindow(window, module, title, capture, false);
    }

    void Gallery::takeQuick(QQuickWindow &window, Module module, const QString &title,
                            std::optional<QRectF> sceneRect) {
        requireCapture(WindowChromeCapture::prepareFrame(window),
                       QStringLiteral("Window did not present a frame: %1").arg(title));
        const auto frame =
            sceneRect ? TestSupport::grabQuickRect(window, *sceneRect) : window.grabWindow();
        addQuickFrame(frame, module, title);
    }

    void Gallery::addQuickFrame(const QImage &frame, Module module, const QString &title) {
        requireCapture(m_output.mkpath(QStringLiteral("modules/%1").arg(moduleId(module))),
                       QStringLiteral("Screenshot directory creation failed"));
        const auto path = imagePath(module, title);
        requireCapture(!frame.isNull() && frame.save(path),
                       QStringLiteral("Screenshot operation failed: %1").arg(title));
        addImage(module, title, path, QStringLiteral("qt-quick-window"));
    }

    void Gallery::writeSheet() const {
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
        QFont headingFont = QGuiApplication::font();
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
                        placement.image.moveTop(y +
                                                (rowImageHeight - placement.image.height()) / 2);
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
                    section.images.append(
                        {entry, QRect(QPoint(imageX, y), entry->image.size()),
                         QRect(x, y + entry->image.height() + captionGap, itemWidth, captionHeight),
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
            minimumWidth = qMax(minimumWidth,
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
                                 Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, entry.title);
                QJsonObject shot{
                    {"caption",       entry.title                                                    },
                    {"file",          m_output.relativeFilePath(entry.path)                          },
                    {"captureMethod", entry.captureMethod                                            },
                    {"sourceSize",    QJsonArray{entry.sourceSize.width(), entry.sourceSize.height()}},
                    {"imageRect",     rectJson(placement.image)                                      },
                    {"captionRect",   rectJson(placement.caption)                                    },
                    {"row",           placement.row                                                  }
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
                QStringLiteral("Screenshot directory, image allocation or summary write failed"));
        }
        const QJsonObject report{
            {"complete", true                                      },
            {"theme",    captureTheme()                            },
            {"themeId",  ThemeManager::instance()->currentThemeId()},
            {"variantId", ThemeManager::instance()->currentVariantId()},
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
              static_cast<long long>(m_entries.size()), static_cast<long long>(sections.size()));
    }

    void Gallery::captureWindow(QQuickWindow &window, Module module, const QString &title,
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

    QString Gallery::imagePath(const Module module, const QString &title) const {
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

    void Gallery::addImage(const Module module, const QString &title, const QString &path,
                           const QString &captureMethod, QJsonObject client) {
        QImage image(path);
        requireCapture(!image.isNull(),
                       QStringLiteral("Screenshot operation failed: %1").arg(path));
        const auto sourceSize = image.size();
        // Preserve readable panel sizes without stretching small dialogs.
        constexpr QSize maximumSize(1168, 850);
        if (image.width() > maximumSize.width() || image.height() > maximumSize.height())
            image = image.scaled(maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        image.setDevicePixelRatio(1);
        m_entries.append(
            {module, title, path, captureMethod, sourceSize, std::move(image), std::move(client)});
    }
}
