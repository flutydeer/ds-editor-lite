#include "AudioExportDialog.h"
#include "AudioExportView.h"
#include "UI/Dialogs/Base/PresetPrompt.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioExporter_p.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <QDir>
#include <QFileInfo>
#include <QKeySequence>
#include <QBuffer>
#include <QListWidget>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QVBoxLayout>
#include <algorithm>

namespace Audio::Internal {
    namespace {
        const auto trackTagSuffix = QStringLiteral("_${trackIndex}_${trackName}");

        QString strippedExtension(QString name) {
            for (const auto type :
                 {AudioExporterConfig::FT_Wav, AudioExporterConfig::FT_Flac,
                  AudioExporterConfig::FT_OggVorbis, AudioExporterConfig::FT_Mp3}) {
                const auto suffix =
                    QStringLiteral(".") + AudioExporterConfig::extensionOfType(type);
                if (name.endsWith(suffix, Qt::CaseInsensitive)) {
                    name.chop(suffix.size());
                    break;
                }
            }
            return name;
        }
    }

    AudioExportDialog::AudioExportDialog(Variant variant, Core::IProjectWindow *windowHandle,
                                         WindowDialogs::Owner parent)
        : Dialog(parent), m_variant(variant),
          m_audioExporter(new AudioExporter(windowHandle, this)) {
        QQmlEngine::setObjectOwnership(this, QQmlEngine::CppOwnership);
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
            m_documentId = runtime->documentVersion().documentId;
        for (const auto *track : appModel->tracks())
            m_trackNames.append(track->name());
        setWindowTitle(advanced() ? tr("Export Audio (Advanced)") : tr("Export Audio"));
        loadConfiguration();
        if (advanced())
            m_presetSelectionIndex = qBound(
                0, m_presetSelectionIndex,
                int(AudioExporter::predefinedPresets().size() + AudioExporter::presets().size()) -
                    1);
        setConfiguration(m_audioExporter->config());
        body()->setContentsMargins({});
        m_view = new AudioExportView(QUrl(QStringLiteral("qrc:/ui/export/ExportConfiguration.qml")),
                                     {
                                         {"editor", QVariant::fromValue(this)}
        },
                                     body());
        m_view->setObjectName(QStringLiteral("audioExportCards"));
        auto *layout = new QVBoxLayout(body());
        layout->setContentsMargins(0, 12, 0, 0);
        layout->addWidget(m_view);

        auto *start = new AccentButton(tr("Export"), this);
        auto *cancel = new Button(tr("Cancel"), this);
        cancel->setObjectName(QStringLiteral("audioExportCancel"));
        setPositiveButton(start);
        setNegativeButton(cancel);
        connect(start, &Button::clicked, this, &AudioExportDialog::runExport);
        connect(cancel, &Button::clicked, this, &Dialog::reject);
        if (advanced()) {
            auto *dryRun = new Button(tr("Dry &Run"), this);
            dryRun->setToolTip(tr("\"Dry Run\" shows the paths of files to export. No files will "
                                  "actually be exported."));
            setNeutralButton(dryRun);
            connect(dryRun, &Button::clicked, this, &AudioExportDialog::showDryRunResult);
        }
        initializeStateMachine();
    }

    AudioExportDialog::~AudioExportDialog() {
        delete m_view;
    }

    QString AudioExportDialog::projectName() const {
        return m_audioExporter->d_func()->projectName();
    }

    QString AudioExportDialog::projectDirectory() const {
        return m_audioExporter->d_func()->projectDirectory();
    }

    void AudioExportDialog::openAdvancedDialog() {
        auto *dialog = new AudioExportDialog(Variant::Advanced, m_audioExporter->windowHandle(),
                                             parentWidget());
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setConfiguration(configuration());
        reject();
        dialog->open();
    }

    void AudioExportDialog::showEvent(QShowEvent *event) {
        Dialog::showEvent(event);
        fitToContent();
    }

    void AudioExportDialog::fitToContent() {
        if (!m_view || !m_view->rootObject())
            return;
        const auto screenSize = screen()->availableGeometry().size();
        const auto minimum = m_view->minimumSizeHint().width();
        const auto limit = qMax(1, screenSize.width() - 80);
        setMinimumWidth(qMin(limit, qMax(320, minimum)));
        const auto target = qMin(limit, qMax(advanced() ? 1000 : 512, minimum));
        resize(target, height());
        layout()->activate();
        const auto desired = qCeil(m_view->rootObject()->implicitHeight());
        const auto chrome = height() - m_view->height();
        resize(target, qMin(int(screenSize.height() * 0.9), desired + chrome));
    }

    int AudioExportDialog::choiceWidth(const QStringList &labels, bool editable) const {
        ComboBox measure(const_cast<AudioExportDialog *>(this));
        measure.setSizeAdjustPolicy(QComboBox::AdjustToContents);
        measure.setEditable(editable);
        measure.addItems(labels);
        measure.ensurePolished();
        return measure.sizeHint().width();
    }

    QString AudioExportDialog::mnemonic(const QString &label) const {
        return QKeySequence::mnemonic(label).toString(QKeySequence::PortableText);
    }

    QVariantMap AudioExportDialog::trackAppearance(qreal devicePixelRatio) const {
        QListWidget styleProbe(const_cast<AudioExportDialog *>(this));
        styleProbe.setObjectName(QStringLiteral("audioExportTracks"));
        styleProbe.ensurePolished();
        auto *entry = new QListWidgetItem(QStringLiteral("X"), &styleProbe);
        entry->setCheckState(Qt::Checked);
        const auto height = styleProbe.sizeHintForIndex(styleProbe.model()->index(0, 0)).height();
        QStyleOptionViewItem option;
        option.initFrom(&styleProbe);
        option.widget = &styleProbe;
        option.features = QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasCheckIndicator;
        option.text = entry->text();
        option.checkState = Qt::Checked;
        option.font = styleProbe.font();
        option.fontMetrics = QFontMetrics(option.font);
        option.rect = QRect(0, 0, 256, height);
        auto *style = styleProbe.style();
        const auto indicator =
            style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option, &styleProbe);
        const auto text = style->subElementRect(QStyle::SE_ItemViewItemText, &option, &styleProbe);
        const auto margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &option, &styleProbe) + 1;
        QVariantMap result{{"height", height}, {"check", indicator}, {"textLeft", text.left() + margin}};
        const auto dpr = qreal(float(devicePixelRatio));
        const auto size = indicator.size() * dpr;
        for (const auto enabled : {false, true}) {
            for (const auto checked : {false, true}) {
                QImage image(size, QImage::Format_ARGB32_Premultiplied);
                image.setDevicePixelRatio(dpr);
                image.fill(Qt::transparent);
                QPainter painter(&image);
                auto state = option;
                state.rect = QRect(QPoint(), indicator.size());
                state.state.setFlag(QStyle::State_Enabled, enabled);
                state.state.setFlag(QStyle::State_On, checked);
                state.state.setFlag(QStyle::State_Off, !checked);
                state.checkState = checked ? Qt::Checked : Qt::Unchecked;
                style->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &state, &painter, &styleProbe);
                painter.end();
                QBuffer png;
                png.open(QIODevice::WriteOnly);
                image.save(&png, "PNG");
                const auto key = QStringLiteral("image%1%2").arg(int(enabled)).arg(int(checked));
                result.insert(key, QUrl(QStringLiteral("data:image/png;base64,") +
                                        QString::fromLatin1(png.data().toBase64())));
            }
        }
        return result;
    }

    QStringList AudioExportDialog::sampleRates() const {
        const QLocale locale;
        QStringList rates;
        for (int rate : {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000, 88200,
                         96000, 128000, 176400, 192000, 256000, 352800, 384000})
            rates.append(locale.toString(rate));
        return rates;
    }

    QVariantMap AudioExportDialog::values() const {
        const auto config = m_audioExporter->config();
        const auto format = config.fileType();
        const auto ogg = format == AudioExporterConfig::FT_OggVorbis;
        const auto mp3 = format == AudioExporterConfig::FT_Mp3;
        QStringList encoders;
        int encoder = config.formatOption();
        if (ogg) {
            for (int quality = 0; quality <= 10; ++quality)
                encoders.append(QString::number(quality));
            encoder = config.formatQuality() / 10;
        } else if (mp3) {
            const auto rates =
                AudioExporterConfig::mp3BitratesForSampleRate(config.formatSampleRate());
            for (const auto rate : rates)
                encoders.append(tr("%1 kbps").arg(rate));
            encoder = rates.indexOf(config.formatBitrate());
        } else {
            encoders = AudioExporterConfig::formatOptionsOfType(format);
        }
        QStringList presets;
        const auto factory = AudioExporter::predefinedPresets();
        if (advanced()) {
            for (const auto &pair : factory)
                presets.append(pair.first);
            presets.append(AudioExporter::presets());
        }
        QVariantList selected;
        for (int row = 0; row < m_trackNames.size(); ++row)
            if (config.sourceOption() == AudioExporterConfig::SO_All ||
                config.source().contains(row))
                selected.append(row);
        const auto files = m_audioExporter->dryRun();
        QString preview;
        if (!files.isEmpty()) {
            const auto path = QFileInfo(files.first()).filePath();
            preview = files.size() == 1 ? path : tr("%1 and %2 files").arg(path).arg(files.size());
        }
        return {
            {"fileType",       format                                                      },
            {"sampleRate",     m_sampleRateText                                            },
            {"channel",        config.formatMono() ? 0 : 1                                 },
            {"encoderChoices", encoders                                                    },
            {"encoderIndex",   encoder                                                     },
            {"quality",        m_qualityText                                               },
            {"encoderTitle",   ogg   ? tr("&Quality")
                             : mp3 ? tr("Bit &rate")
                                   : tr("Bit &depth")          },
            {"compression",    config.formatCompression()                                  },
            {"fileName",       m_fileName                                                  },
            {"directory",      config.fileDirectory()                                      },
            {"suffix",         "." + AudioExporterConfig::extensionOfType(format)          },
            {"mixing",         config.mixingOption()                                       },
            {"muteSolo",       config.isMuteSoloEnabled()                                  },
            {"source",         config.sourceOption()                                       },
            {"selectedTracks", selected                                                    },
            {"presetNames",    presets                                                     },
            {"presetIndex",    m_presetSelectionIndex                                      },
            {"customPreset",   m_presetSelectionIndex >= factory.size()                    },
            {"warnings",
             AudioExporter::warningText(m_audioExporter->warning()).join(QLatin1Char('\n'))},
            {"preview",        preview                                                     }
        };
    }

    void AudioExportDialog::setConfiguration(const AudioExporterConfig &source) {
        auto config = source;
        m_fileName = strippedExtension(config.fileName());
        if (m_fileName.endsWith(trackTagSuffix))
            m_fileName.chop(trackTagSuffix.size());
        if (!advanced() && m_fileName == QStringLiteral("${projectName}"))
            m_fileName.clear();
        if (config.sourceOption() == AudioExporterConfig::SO_Selected)
            config.setSourceOption(AudioExporterConfig::SO_Custom);
        m_sampleRateText = QLocale().toString(config.formatSampleRate());
        m_qualityText = QString::number(qBound(0, config.formatQuality() / 10, 10));
        applyConfig(config);
    }

    AudioExporterConfig AudioExportDialog::configuration() {
        return m_audioExporter->config();
    }

    QString AudioExportDialog::composedFileName(const AudioExporterConfig &config) const {
        auto base = strippedExtension(m_fileName.trimmed());
        if (base.isEmpty())
            base = QStringLiteral("${projectName}");
        if (config.mixingOption() != AudioExporterConfig::MO_Mixed &&
            !base.contains(QStringLiteral("${trackName}")) &&
            !base.contains(QStringLiteral("${trackIndex}")))
            base += trackTagSuffix;
        return base + QLatin1Char('.') + AudioExporterConfig::extensionOfType(config.fileType());
    }

    void AudioExportDialog::applyConfig(AudioExporterConfig config) {
        config.setFileName(composedFileName(config));
        config.setTimeRange(AudioExporterConfig::TR_All);
        if (!advanced())
            config.setSourceOption(AudioExporterConfig::SO_All);
        if (config.sourceOption() == AudioExporterConfig::SO_All)
            config.setSource({});
        if (config.fileType() == AudioExporterConfig::FT_Mp3)
            config.setFormatBitrate(AudioExporterConfig::mp3BitrateForSampleRate(
                config.formatBitrate(), config.formatSampleRate()));
        if (config.fileType() == AudioExporterConfig::FT_Wav ||
            config.fileType() == AudioExporterConfig::FT_Flac) {
            const auto options = AudioExporterConfig::formatOptionsOfType(config.fileType());
            config.setFormatOption(
                qBound(0, config.formatOption(), qMax(0, int(options.size()) - 1)));
        }
        m_audioExporter->setConfig(config);
        emit formChanged();
    }

    void AudioExportDialog::setFileType(int index) {
        if (index < 0 || index > AudioExporterConfig::FT_Mp3)
            return;
        auto config = configuration();
        config.setFileType(static_cast<AudioExporterConfig::FileType>(index));
        applyConfig(config);
    }

    void AudioExportDialog::setChannel(int index) {
        auto config = configuration();
        config.setFormatMono(index == 0);
        applyConfig(config);
    }

    void AudioExportDialog::setSampleRate(const QString &text) {
        m_sampleRateText = text;
        auto config = configuration();
        config.setFormatSampleRate(QLocale().toDouble(text));
        applyConfig(config);
    }

    void AudioExportDialog::setEncoderOption(int index) {
        auto config = configuration();
        if (config.fileType() == AudioExporterConfig::FT_OggVorbis) {
            setQuality(QString::number(index), true);
            return;
        }
        if (config.fileType() == AudioExporterConfig::FT_Mp3) {
            const auto rates =
                AudioExporterConfig::mp3BitratesForSampleRate(config.formatSampleRate());
            if (index < 0 || index >= rates.size())
                return;
            config.setFormatBitrate(rates[index]);
        } else {
            config.setFormatOption(index);
        }
        applyConfig(config);
    }

    void AudioExportDialog::setQuality(const QString &text, bool finished) {
        auto config = configuration();
        bool ok = false;
        const int quality = qBound(0, text.toInt(&ok), 10);
        if (ok)
            config.setFormatQuality(quality * 10);
        m_qualityText = finished ? QString::number(config.formatQuality() / 10) : text;
        applyConfig(config);
    }

    void AudioExportDialog::setCompression(int level) {
        auto config = configuration();
        config.setFormatCompression(qBound(0, level, 8));
        applyConfig(config);
    }

    void AudioExportDialog::setFileName(const QString &text) {
        m_fileName = strippedExtension(text);
        applyConfig(configuration());
    }

    void AudioExportDialog::setDirectory(const QString &text) {
        auto config = configuration();
        config.setFileDirectory(text);
        applyConfig(config);
    }

    void AudioExportDialog::setMixing(int index) {
        auto config = configuration();
        config.setMixingOption(static_cast<AudioExporterConfig::MixingOption>(index));
        applyConfig(config);
    }

    void AudioExportDialog::setMuteSolo(bool enabled) {
        auto config = configuration();
        config.setMuteSoloEnabled(enabled);
        applyConfig(config);
    }

    void AudioExportDialog::setSourceOption(int index) {
        auto config = configuration();
        if (index == AudioExporterConfig::SO_Selected)
            return;
        if (index == AudioExporterConfig::SO_Custom &&
            config.sourceOption() == AudioExporterConfig::SO_All) {
            QList<int> rows;
            for (int row = 0; row < m_trackNames.size(); ++row)
                rows.append(row);
            config.setSource(rows);
        }
        config.setSourceOption(static_cast<AudioExporterConfig::SourceOption>(index));
        applyConfig(config);
    }

    void AudioExportDialog::setSelectedTracks(const QList<int> &indexes) {
        auto config = configuration();
        if (config.sourceOption() != AudioExporterConfig::SO_Custom)
            return;
        QList<int> selected;
        for (int i = 0; i < m_trackNames.size(); ++i)
            if (indexes.contains(i))
                selected.append(i);
        config.setSource(selected);
        applyConfig(config);
    }

    void AudioExportDialog::selectPreset(int index) {
        const auto builtins = AudioExporter::predefinedPresets();
        const auto names = AudioExporter::presets();
        if (index < 0 || index >= builtins.size() + names.size())
            return;
        m_presetSelectionIndex = index;
        setConfiguration(index < builtins.size()
                             ? builtins[index].second
                             : AudioExporter::preset(names[index - builtins.size()]));
    }

    void AudioExportDialog::savePreset() {
        if (m_presetPrompt) {
            if (m_presetPrompt->isVisible())
                m_presetPrompt->requestActivate();
            return;
        }
        const auto presets = values().value("presetNames").toStringList();
        requestPresetName(presets.value(m_presetSelectionIndex));
    }

    void AudioExportDialog::requestPresetName(const QString &initial) {
        m_presetPrompt = PresetPrompt::open(*this, *m_view, PresetPrompt::Kind::Name,
                                           tr("Preset name"), initial, [this](auto answer) {
            m_presetPrompt.clear();
            if (!answer || answer->isEmpty())
                return;
            const auto name = *answer;
            if (!AudioExporter::presets().contains(name)) {
                storePreset(name);
                return;
            }
            const auto message = tr("Preset \"%1\" already exists. Overwrite it?").arg(name);
            m_presetPrompt = PresetPrompt::open(*this, *m_view, PresetPrompt::Kind::Confirmation,
                                                message, {}, [this, name](auto confirmed) {
                m_presetPrompt.clear();
                if (confirmed)
                    storePreset(name);
                else
                    requestPresetName(name);
            });
        });
    }

    void AudioExportDialog::storePreset(const QString &name) {
        AudioExporter::addPreset(name, configuration());
        selectPreset(int(AudioExporter::predefinedPresets().size() +
                         AudioExporter::presets().indexOf(name)));
    }

    void AudioExportDialog::deletePreset() {
        const auto builtins = AudioExporter::predefinedPresets().size();
        const auto name = AudioExporter::presets().value(m_presetSelectionIndex - builtins);
        if (name.isEmpty() || !AudioExporter::removePreset(name))
            return;
        selectPreset(
            qMin(m_presetSelectionIndex, int(builtins + AudioExporter::presets().size()) - 1));
    }

    void AudioExportDialog::browseFile() {
        const auto start =
            QDir(projectDirectory()).absoluteFilePath(configuration().fileDirectory());
        const auto directory =
            WindowDialogs::getExistingDirectory(this, tr("Select Output Folder"), start);
        if (!directory.isEmpty()) {
            const auto canonical = QFileInfo(directory).canonicalFilePath();
            setDirectory(canonical.isEmpty() ? directory : canonical);
        }
    }

    void AudioExportDialog::showDryRunResult() {
        QDialog dialog(this);
        dialog.setWindowModality(Qt::WindowModal);
        dialog.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        dialog.setWindowTitle(tr("Dry Run"));

        const auto paths = m_audioExporter->dryRun();
        QHash<QString, int> occurrences;
        for (const auto &path : paths)
            ++occurrences[path];
        QVariantList files;
        for (const auto &path : paths) {
            AudioExporter::Warning warning;
            if (QFileInfo(path).isFile())
                warning |= AudioExporter::W_WillOverwrite;
            if (occurrences.value(path) > 1)
                warning |= AudioExporter::W_DuplicatedFile;
            files.append(QVariantMap{
                {"path",    path                                          },
                {"warning", AudioExporter::warningText(warning).join('\n')}
            });
        }
        auto *layout = new QVBoxLayout(&dialog);
        layout->setContentsMargins({});
        auto *view = new AudioExportView(
            QUrl(QStringLiteral("qrc:/ui/export/ExportDryRun.qml")),
            {
                {"files",    files                                                 },
                {"warnings", AudioExporter::warningText(m_audioExporter->warning())}
        },
            &dialog);
        layout->addWidget(view);
        connect(view->rootObject(), SIGNAL(accepted()), &dialog, SLOT(accept()));
        dialog.resize(600, 400);
        WindowDialogs::exec(dialog);
    }
}
