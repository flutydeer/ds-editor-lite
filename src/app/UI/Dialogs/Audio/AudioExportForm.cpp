#include "AudioExportDialog.h"
#include <numeric>
#include "UI/Dialogs/Base/PresetPrompt.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Modules/Audio/AudioExporter_p.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include <lite/GUI/Utils/WindowDialogs.h>
#include <lite/Support/ObjectContext.h>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QKeySequence>
#include <QBuffer>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QtMath>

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
        : AudioExportFormWindow(parent), m_variant(variant),
          m_audioExporter(new AudioExporter(windowHandle, this)) {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
            m_documentId = runtime->documentVersion().documentId;
        for (const auto *track : appModel->tracks())
            m_trackNames.append(track->name());
        setTitle(advanced() ? tr("Export Audio (Advanced)") : tr("Export Audio"));
        loadConfiguration();
        if (advanced())
            m_presetSelectionIndex = qBound(
                0, m_presetSelectionIndex,
                int(AudioExporter::predefinedPresets().size() + AudioExporter::presets().size()) -
                    1);
        setConfiguration(m_audioExporter->config());
        setFormMargins({0, 12, 0, 0});
        auto *form = setExportFormSource(
            QUrl(QStringLiteral("qrc:/ui/export/ExportConfiguration.qml")),
            {{"editor", QVariant::fromValue(this)}});
        connect(form, &QQuickItem::implicitHeightChanged, this,
                &AudioExportDialog::updateMinimumFormHeight);
        QList<Command> commands{
            {int(Action::Export), tr("Export"), QDialogButtonBox::AcceptRole, true},
            {int(Action::Cancel), tr("Cancel"), QDialogButtonBox::RejectRole},
        };
        if (advanced()) {
            commands.append({int(Action::DryRun), tr("Dry &Run"), QDialogButtonBox::ActionRole,
                             false, true,
                             tr("\"Dry Run\" shows the paths of files to export. No files will "
                                "actually be exported.")});
        }
        setCommands(commands);
        connect(this, &QuickFormDialog::commandTriggered, this, [this](int id) {
            switch (static_cast<Action>(id)) {
                case Action::Export: runExport(); break;
                case Action::Cancel: reject(); break;
                case Action::DryRun: showDryRunResult(); break;
            }
        });
        initializeStateMachine();
    }

    void AudioExportDialog::openForOwner(Variant variant, WindowDialogs::Owner owner) {
        auto *dialog = new AudioExportDialog(variant, owner);
        dialog->showOwnedWindow();
    }

    void AudioExportDialog::showOwnedWindow() {
        connect(this, &QuickFormDialog::finished, this, &QObject::deleteLater);
        if (auto *owner = transientParent())
            connect(owner, &QObject::destroyed, this, &QObject::deleteLater);
        setModality(Qt::WindowModal);
        show();
        requestActivate();
    }

    QString AudioExportDialog::projectName() const {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        return m_audioExporter->d_func()->projectName();
    }

    QString AudioExportDialog::projectDirectory() const {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        return m_audioExporter->d_func()->projectDirectory();
    }

    void AudioExportDialog::openAdvancedDialog() {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        auto *dialog = new AudioExportDialog(Variant::Advanced, m_audioExporter->windowHandle(),
                                             transientParent());
        dialog->setConfiguration(configuration());
        reject();
        dialog->showOwnedWindow();
    }

    void AudioExportDialog::showEvent(QShowEvent *event) {
        fitToContent();
        AudioExportFormWindow::showEvent(event);
    }

    void AudioExportDialog::fitToContent() {
        constexpr int horizontalReserve = 80;
        constexpr qreal maximumHeightFraction = 0.9;
        const auto *form = formItem();
        const auto workArea = screen() ? screen()->availableGeometry() : QRect();
        const int preferredWidth = qCeil(form->implicitWidth());
        const int widthLimit = workArea.isValid() ? qMax(1, workArea.width() - horizontalReserve)
                                                  : preferredWidth;
        setMinimumWidth(qMin(widthLimit, contentMinimum().width()));
        const int targetWidth = qMin(widthLimit, preferredWidth);
        // Wrapped descriptions depend on the final width before the first window exposure.
        rootObject()->setWidth(targetWidth);
        updateMinimumFormHeight();
        const int preferredHeight = qCeil(form->implicitHeight()) + chromeHeight(targetWidth);
        const int heightLimit = workArea.isValid() ? int(workArea.height() * maximumHeightFraction)
                                                   : preferredHeight;
        resize(targetWidth, qMax(minimumHeight(), qMin(heightLimit, preferredHeight)));
    }

    int AudioExportDialog::choiceWidth(const QStringList &labels, bool editable,
                                       const QFont &font) const {
        const QFontMetrics metrics(font);
        int widest = 0;
        for (const auto &label : labels)
            widest = qMax(widest, metrics.boundingRect(label).width());
        // Reserve the outer insets, the label's one-pixel side margins, and the drop-down.
        constexpr int outerInsets = 2 * 9;
        constexpr int labelInsets = 2;
        constexpr int dropDownWidth = 28;
        return widest + outerInsets + labelInsets + dropDownWidth + int(editable);
    }

    QString AudioExportDialog::mnemonic(const QString &label) const {
        return QKeySequence::mnemonic(label).toString(QKeySequence::PortableText);
    }

    ExportTrackAppearance AudioExportDialog::trackAppearance(qreal devicePixelRatio, const QFont &font,
                                                   const QColor &ink) const {
        constexpr int horizontalInset = 8;
        constexpr int verticalInset = 4;
        QStyleOptionViewItem option;
        option.features = QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasCheckIndicator;
        option.text = QStringLiteral("X");
        option.checkState = Qt::Checked;
        option.font = font;
        option.fontMetrics = QFontMetrics(font);
        option.palette = QGuiApplication::palette();
        option.palette.setColor(QPalette::Text, ink);
        option.state = QStyle::State_Enabled;
        const auto *style = QApplication::style();
        const auto content = style->sizeFromContents(QStyle::CT_ItemViewItem, &option, {});
        option.rect = QRect(horizontalInset, verticalInset, 256, content.height());
        const auto indicator = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &option);
        const auto text = style->subElementRect(QStyle::SE_ItemViewItemText, &option);
        const auto margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, &option) + 1;
        ExportTrackAppearance result{content.height() + 2 * verticalInset, indicator,
                                     text.left() + margin, {}};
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
                style->drawPrimitive(QStyle::PE_IndicatorItemViewItemCheck, &state, &painter);
                painter.end();
                QBuffer png;
                png.open(QIODevice::WriteOnly);
                image.save(&png, "PNG");
                result.icons[enabled][checked] = QUrl(QStringLiteral("data:image/png;base64,") +
                                                     QString::fromLatin1(png.data().toBase64()));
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

    ExportEncoding AudioExportDialog::describeEncoding(const AudioExporterConfig &config) const {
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
        return {.fileType = format,
                .suffix = "." + AudioExporterConfig::extensionOfType(format),
                .sampleRate = m_encoding.sampleRate,
                .channel = config.formatMono() ? 0 : 1,
                .encoderChoices = encoders,
                .encoderIndex = encoder,
                .quality = m_encoding.quality,
                .encoderTitle = ogg ? tr("&Quality") : mp3 ? tr("Bit &rate") : tr("Bit &depth"),
                .compression = config.formatCompression(),
                .editableQuality = ogg,
                .hasCompression = format == AudioExporterConfig::FT_Flac};
    }

    ExportMix AudioExportDialog::describeMix(const AudioExporterConfig &config) const {
        const auto source = config.sourceOption();
        QList<int> selected;
        if (source == AudioExporterConfig::SO_All) {
            selected.resize(m_trackNames.size());
            std::iota(selected.begin(), selected.end(), 0);
        } else {
            const auto tracks = config.source();
            for (int row = 0; row < m_trackNames.size(); ++row)
                if (tracks.contains(row))
                    selected.append(row);
        }
        return {.mixing = config.mixingOption(),
                .muteSolo = config.isMuteSoloEnabled(),
                .source = source,
                .customSelection = source == AudioExporterConfig::SO_Custom,
                .selectedTracks = selected};
    }

    QStringList AudioExportDialog::presetNames() const {
        if (!advanced())
            return {};
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        QStringList names;
        const auto builtins = AudioExporter::predefinedPresets();
        for (const auto &preset : builtins)
            names.append(preset.first);
        names.append(AudioExporter::presets());
        return names;
    }

    bool AudioExportDialog::customPreset() const {
        return m_presetSelectionIndex >= AudioExporter::predefinedPresets().size();
    }

    QString AudioExportDialog::preview() const {
        const auto files = m_audioExporter->dryRun();
        if (files.isEmpty())
            return {};
        const auto path = QFileInfo(files.first()).filePath();
        return files.size() == 1 ? path : tr("%1 and %2 files").arg(path).arg(files.size());
    }

    QString AudioExportDialog::warnings() const {
        return AudioExporter::warningText(m_audioExporter->warning()).join(QLatin1Char('\n'));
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
        m_encoding.sampleRate = QLocale().toString(config.formatSampleRate());
        m_encoding.quality = QString::number(qBound(0, config.formatQuality() / 10, 10));
        applyConfig(config, Change::All);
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

    void AudioExportDialog::applyConfig(AudioExporterConfig config, Change change) {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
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
        const bool encodingChangedNow = change == Change::All || change == Change::Encoding;
        const bool mixChangedNow = change == Change::All || change == Change::Mix;
        if (encodingChangedNow)
            m_encoding = describeEncoding(config);
        if (mixChangedNow)
            m_mix = describeMix(config);
        if (encodingChangedNow)
            emit encodingChanged();
        if (change == Change::All || change == Change::Destination)
            emit destinationChanged();
        if (mixChangedNow)
            emit mixChanged();
        emit previewChanged();
    }

    void AudioExportDialog::setFileType(int index) {
        if (index < 0 || index > AudioExporterConfig::FT_Mp3)
            return;
        auto config = configuration();
        config.setFileType(static_cast<AudioExporterConfig::FileType>(index));
        applyConfig(config, Change::Encoding);
    }

    void AudioExportDialog::setChannel(int index) {
        auto config = configuration();
        config.setFormatMono(index == 0);
        applyConfig(config, Change::Encoding);
    }

    void AudioExportDialog::setSampleRate(const QString &text) {
        m_encoding.sampleRate = text;
        auto config = configuration();
        config.setFormatSampleRate(QLocale().toDouble(text));
        applyConfig(config, Change::Encoding);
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
        applyConfig(config, Change::Encoding);
    }

    void AudioExportDialog::setQuality(const QString &text, bool finished) {
        auto config = configuration();
        bool ok = false;
        const int quality = qBound(0, text.toInt(&ok), 10);
        if (ok)
            config.setFormatQuality(quality * 10);
        m_encoding.quality = finished ? QString::number(config.formatQuality() / 10) : text;
        applyConfig(config, Change::Encoding);
    }

    void AudioExportDialog::setCompression(int level) {
        auto config = configuration();
        config.setFormatCompression(qBound(0, level, 8));
        applyConfig(config, Change::Encoding);
    }

    void AudioExportDialog::setFileName(const QString &text) {
        m_fileName = strippedExtension(text);
        applyConfig(configuration(), Change::Destination);
    }

    void AudioExportDialog::setDirectory(const QString &text) {
        auto config = configuration();
        config.setFileDirectory(text);
        applyConfig(config, Change::Destination);
    }

    void AudioExportDialog::setMixing(int index) {
        auto config = configuration();
        config.setMixingOption(static_cast<AudioExporterConfig::MixingOption>(index));
        applyConfig(config, Change::Mix);
    }

    void AudioExportDialog::setMuteSolo(bool enabled) {
        auto config = configuration();
        config.setMuteSoloEnabled(enabled);
        applyConfig(config, Change::Mix);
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
        applyConfig(config, Change::Mix);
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
        applyConfig(config, Change::Mix);
    }

    void AudioExportDialog::selectPreset(int index) {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto builtins = AudioExporter::predefinedPresets();
        const auto names = AudioExporter::presets();
        if (index < 0 || index >= builtins.size() + names.size())
            return;
        m_presetSelectionIndex = index;
        setConfiguration(index < builtins.size()
                             ? builtins[index].second
                             : AudioExporter::preset(names[index - builtins.size()]));
        emit presetsChanged();
    }

    void AudioExportDialog::savePreset() {
        if (m_presetPrompt) {
            if (m_presetPrompt->isVisible())
                m_presetPrompt->requestActivate();
            return;
        }
        requestPresetName(presetNames().value(m_presetSelectionIndex));
    }

    void AudioExportDialog::requestPresetName(const QString &initial) {
        m_presetPrompt = PresetPrompt::open(*this, PresetPrompt::Kind::Name,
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
            m_presetPrompt = PresetPrompt::open(*this, PresetPrompt::Kind::Confirmation,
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
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto builtins = AudioExporter::predefinedPresets().size();
        const auto name = AudioExporter::presets().value(m_presetSelectionIndex - builtins);
        if (name.isEmpty() || !AudioExporter::removePreset(name))
            return;
        selectPreset(
            qMin(m_presetSelectionIndex, int(builtins + AudioExporter::presets().size()) - 1));
    }

    void AudioExportDialog::browseFile() {
        const SingletonRegistry::Scope scope(ObjectContext::of(this));
        const auto start =
            QDir(projectDirectory()).absoluteFilePath(configuration().fileDirectory());
        WindowDialogs::chooseDirectory(this, tr("Select Output Folder"), start,
            [this](const QString &directory) {
                const auto canonical = QFileInfo(directory).canonicalFilePath();
                setDirectory(canonical.isEmpty() ? directory : canonical);
            });
    }

    void AudioExportDialog::showDryRunResult() {
        if (auto *open = WindowDialogs::blockingWindow(*this)) {
            open->requestActivate();
            return;
        }
        auto *dialog = new AudioExportFormWindow(this, QuickDialogWindow::Frame::Native);
        dialog->QObject::setParent(this);
        dialog->setProjectModal();
        dialog->setTitle(tr("Dry Run"));
        dialog->setFormMargins({});

        const auto paths = m_audioExporter->dryRun();
        QHash<QString, int> occurrences;
        for (const auto &path : paths)
            ++occurrences[path];
        QList<ExportPreviewFile> files;
        files.reserve(paths.size());
        for (const auto &path : paths) {
            AudioExporter::Warning warning{};
            if (QFileInfo(path).isFile())
                warning |= AudioExporter::W_WillOverwrite;
            if (occurrences.value(path) > 1)
                warning |= AudioExporter::W_DuplicatedFile;
            files.append(ExportPreviewFile{path, AudioExporter::warningText(warning).join('\n')});
        }
        auto *form = dialog->setExportFormSource(
            QUrl(QStringLiteral("qrc:/ui/export/ExportDryRun.qml")),
            {{"files", QVariant::fromValue(files)},
             {"warnings", AudioExporter::warningText(m_audioExporter->warning())}});
        connect(this, &QWindow::visibleChanged, dialog, [dialog](bool visible) {
            if (!visible)
                dialog->reject();
        });
        connect(dialog, &QuickFormDialog::finished, dialog, &QObject::deleteLater);
        dialog->setMinimumSize(dialog->contentMinimum());
        dialog->resize(600, 400);
        form->forceActiveFocus();
        dialog->show();
    }
}
