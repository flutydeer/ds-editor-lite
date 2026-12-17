#include "AudioExportDialog.h"
#include <lite/GUI/Utils/WindowDialogs.h>
#include "AudioExportProgressDialog.h"
#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Dialogs/Base/MessageDialog.h"
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Track.h>
#include "Modules/Audio/AudioSettings.h"

#include <limits>

#include <QBoxLayout>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleValidator>
#include <QFileInfo>
#include <QGroupBox>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QState>
#include <QStateMachine>

#include <algorithm>
#include <array>

#include <lite/GUI/Controls/AccentButton.h>
#include <lite/GUI/Controls/Button.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/LineEdit.h>
#include <lite/GUI/Controls/OptionListCard.h>
#include <lite/GUI/Controls/OptionsCardItem.h>
#include <lite/GUI/Controls/OverlayScrollBar.h>
#include <lite/GUI/Controls/SmoothScroller.h>
#include <lite/GUI/Controls/SwitchButton.h>
#include <lite/GUI/Controls/Toast.h>
#include <lite/GUI/Controls/ToolButton.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>
#include <lite/Support/ShellUtils.h>

#include <Modules/Audio/AudioExporter_p.h>

namespace Audio::Internal {

    namespace {
        const std::array<AudioExporterConfig::FileType, 4> knownFileTypes{
            AudioExporterConfig::FT_Wav,
            AudioExporterConfig::FT_Flac,
            AudioExporterConfig::FT_OggVorbis,
            AudioExporterConfig::FT_Mp3,
        };

        // The separated-export suffix is appended to the file name unless the
        // user already placed a track tag.
        const QString trackTagSuffix = QStringLiteral("_${trackIndex}_${trackName}");

        QString strippedExtension(QString fileName) {
            for (const auto type : knownFileTypes) {
                const auto suffix = QLatin1Char('.') + AudioExporterConfig::extensionOfType(type);
                if (fileName.endsWith(suffix, Qt::CaseInsensitive)) {
                    fileName.chop(suffix.size());
                    break;
                }
            }
            return fileName;
        }

        void sizeComboToContent(ComboBox *combo) {
            // Each control takes the width of its widest item, so a row shows as
            // much as it needs instead of a width shared with its neighbours.
            combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        }

        // Rows keep the title at its natural width, then a stretchable gap of at
        // least the given width, then the controls at their own widths.
        constexpr int controlGap = 40;

        OptionsCardItem *addRow(OptionListCard *card, const QString &title, QWidget *control,
                                bool expand = false) {
            auto *item = card->addItem(title, control, expand);
            item->setControlGap(controlGap);
            return item;
        }

        OptionsCardItem *addRow(OptionListCard *card, const QString &title,
                                const QList<QWidget *> &controls) {
            auto *item = card->addItem(title, controls);
            item->setControlGap(controlGap);
            return item;
        }

        OptionsCardItem *addRow(OptionListCard *card, const QString &title,
                                const QString &description, QWidget *control) {
            auto *item = card->addItem(title, description, control);
            item->setControlGap(controlGap);
            return item;
        }
    }

    AudioExportDialog::AudioExportDialog(const Variant variant, Core::IProjectWindow *windowHandle,
                                         QWidget *parent)
        : Dialog(parent), m_variant(variant), m_advancedLink(nullptr), m_cardsScroll(nullptr),
          m_warningCard(nullptr),
          m_warningLabel(nullptr), m_dryRunButton(nullptr), m_qualityValidator(nullptr),
          m_presetCard(nullptr), m_mixerCard(nullptr), m_formatCard(nullptr), m_outputCard(nullptr),
          m_presetComboBox(nullptr), m_presetDeleteButton(nullptr), m_fileTypeComboBox(nullptr),
          m_formatSampleRateComboBox(nullptr), m_formatMonoComboBox(nullptr), m_encoderItem(nullptr),
          m_encoderComboBox(nullptr), m_compressionItem(nullptr), m_compressionComboBox(nullptr),
          m_fileNameEdit(nullptr), m_fileNameSuffixLabel(nullptr),
          m_fileDirectoryEdit(nullptr), m_mixingOptionComboBox(nullptr),
          m_fileNamePreviewLabel(nullptr), m_keepOpenCheckBox(nullptr),
          m_enableMuteSoloSwitch(nullptr), m_sourceComboBox(nullptr), m_sourceListWidget(nullptr),
          m_audioExporter(new AudioExporter(windowHandle, this)), m_stateMachine(nullptr) {
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>())
            m_documentId = runtime->documentVersion().documentId;
        setWindowTitle(advanced() ? tr("Export Audio (Advanced)") : tr("Export Audio"));

        buildChrome();
        loadConfiguration();
        rebuildCards();
        updateView();
        initializeStateMachine();
    }

    AudioExportDialog::~AudioExportDialog() = default;

    void AudioExportDialog::buildChrome() {
        // The scroll area spans the whole body so its overlay scrollbar sits on the
        // window edge, and the page layout carries the side padding instead.
        body()->setContentsMargins({});
        auto *mainLayout = new QVBoxLayout(body());
        mainLayout->setContentsMargins(0, 12, 0, 0);
        mainLayout->setSpacing(12);

        // Rows outside the scroll area keep the page's side padding.
        const auto addInsetRow = [&mainLayout](QWidget *widget) {
            auto *row = new QHBoxLayout;
            row->setContentsMargins(12, 0, 12, 0);
            row->addWidget(widget);
            mainLayout->addLayout(row);
        };

        const auto scrollArea = new QScrollArea;
        scrollArea->setObjectName(QStringLiteral("audioExportCards"));
        scrollArea->setWidgetResizable(true);
        scrollArea->setFrameShape(QFrame::NoFrame);
        scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        // A scroll area fills its viewport with the palette base color by
        // default, which would show as a bright page behind the cards.
        scrollArea->viewport()->setAutoFillBackground(false);
        // Overlay scrollbar: the native bar is disabled (no space reserved), so
        // scrollbar visibility never changes the card width.
        OverlayScrollBar::install(scrollArea, Qt::Vertical);
        auto *smoothScroller = new SmoothScroller(scrollArea);
        smoothScroller->attachTo(scrollArea);
        m_cardsScroll = scrollArea;
        mainLayout->addWidget(scrollArea, 1);

        if (advanced()) {
            m_keepOpenCheckBox =
                new QCheckBox(tr("&Keep this dialog open after successful export"), this);
            m_keepOpenCheckBox->setObjectName(QStringLiteral("audioExportKeepOpen"));
            addInsetRow(m_keepOpenCheckBox);
        }

        m_warningCard = new QWidget(this);
        m_warningCard->setObjectName(QStringLiteral("audioExportWarningCard"));
        m_warningCard->setAttribute(Qt::WA_StyledBackground);
        const auto warningLayout = new QHBoxLayout(m_warningCard);
        warningLayout->setContentsMargins(12, 10, 12, 10);
        warningLayout->setSpacing(8);
        const auto warningIcon = new QLabel(m_warningCard);
        auto warningColor =
            ThemeManager::instance()->semanticColor(QStringLiteral("status.warning"));
        if (!warningColor.isValid())
            warningColor = QColor(255, 205, 155);
        warningIcon->setPixmap(IconUtils::renderTintedSvgPixmap(
            QStringLiteral(":/svg/icons/warning_16_filled.svg"), QSize(16, 16), warningColor,
            devicePixelRatioF()));
        warningIcon->setFixedSize(16, 16);
        warningLayout->addWidget(warningIcon, 0, Qt::AlignTop);
        m_warningLabel = new QLabel(m_warningCard);
        m_warningLabel->setObjectName(QStringLiteral("audioExportWarningText"));
        m_warningLabel->setWordWrap(true);
        warningLayout->addWidget(m_warningLabel, 1);
        m_warningCard->setVisible(false);
        addInsetRow(m_warningCard);

        if (!advanced()) {
            // The simple variant points at the dialog that exposes the rest. The
            // link joins the page so it follows the cards.
            m_advancedLink = new QPushButton(tr("Advanced export..."), this);
            m_advancedLink->setObjectName(QStringLiteral("audioExportAdvancedLink"));
            m_advancedLink->setCursor(Qt::PointingHandCursor);
            connect(m_advancedLink, &QAbstractButton::clicked, this,
                    &AudioExportDialog::openAdvancedDialog);
        }

        auto *exportButton = new AccentButton(tr("Export"), this);
        auto *cancelButton = new Button(tr("Cancel"), this);
        cancelButton->setObjectName(QStringLiteral("audioExportCancel"));
        setPositiveButton(exportButton);
        setNegativeButton(cancelButton);

        connect(exportButton, &QAbstractButton::clicked, this, &AudioExportDialog::runExport);
        connect(cancelButton, &QAbstractButton::clicked, this, &Dialog::reject);

        if (advanced()) {
            m_dryRunButton = new Button(tr("Dry &Run"), this);
            m_dryRunButton->setToolTip(tr(
                "\"Dry Run\" shows the paths of files to export. No files will actually be exported."));
            setNeutralButton(m_dryRunButton);
            connect(m_dryRunButton, &QAbstractButton::clicked, this,
                    &AudioExportDialog::showDryRunResult);
        }

        m_qualityValidator = new QIntValidator(0, 10, this);
    }

    void AudioExportDialog::openAdvancedDialog() {
        auto *advancedDialog = new AudioExportDialog(Variant::Advanced, parentWidget());
        advancedDialog->setAttribute(Qt::WA_DeleteOnClose);
        advancedDialog->setConfiguration(configuration());
        reject();
        advancedDialog->open();
    }

    void AudioExportDialog::setConfiguration(const AudioExporterConfig &config) {
        m_audioExporter->setConfig(config);
        if (m_fileNameEdit)
            updateView();
    }

    AudioExporterConfig AudioExportDialog::configuration() {
        updateConfig();
        return m_audioExporter->config();
    }

    void AudioExportDialog::loadConfiguration() {
        m_presetSelectionIndex = rememberedPresetIndex();
        const auto lastConfig = AudioSettings::audioExporterLastConfig();
        if (!lastConfig.isEmpty()) {
            m_audioExporter->setConfig(AudioExporterConfig::fromVariantMap(lastConfig));
            return;
        }
        // Without a recorded configuration the export starts from the preset
        // used last, then from the configuration defaults.
        const auto presets = AudioExporter::predefinedPresets();
        if (m_presetSelectionIndex < 0)
            return;
        if (m_presetSelectionIndex < static_cast<int>(presets.size())) {
            m_audioExporter->setConfig(presets.at(m_presetSelectionIndex).second);
            return;
        }
        const auto name =
            AudioExporter::presets().value(m_presetSelectionIndex - int(presets.size()));
        if (!name.isEmpty())
            m_audioExporter->setConfig(AudioExporter::preset(name));
    }

    int AudioExportDialog::rememberedPresetIndex() const {
        Automation::AudioSettingsDto audioSettings;
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
            const auto snapshot = runtime->settings().getSettings();
            if (snapshot)
                audioSettings = snapshot.get().audio;
        }
        if (!audioSettings.currentAudioExporterPresetIsName)
            return audioSettings.legacyAudioExporterPresetIndex;
        const auto position =
            AudioExporter::presets().indexOf(audioSettings.currentAudioExporterPreset);
        return position < 0 ? -1
                            : int(AudioExporter::predefinedPresets().size()) + int(position);
    }

    OptionListCard *AudioExportDialog::createPresetCard() {
        const auto card = new OptionListCard;
        card->setTitleVisible(false);

        m_presetComboBox = new ComboBox;
        m_presetComboBox->setObjectName(QStringLiteral("audioExportPreset"));
        m_presetComboBox->setMinimumWidth(180);
        for (const auto &preset : AudioExporter::predefinedPresets())
            m_presetComboBox->addItem(preset.first);
        for (const auto &name : AudioExporter::presets())
            m_presetComboBox->addItem(name, name);

        m_presetDeleteButton = new QPushButton(tr("&Delete"));
        const auto saveAsButton = new QPushButton(tr("Save &As..."));
        addRow(card, tr("&Preset"),
                      QList<QWidget *>{m_presetComboBox, saveAsButton, m_presetDeleteButton});

        m_presetComboBox->setCurrentIndex(
            std::clamp(m_presetSelectionIndex, 0, m_presetComboBox->count() - 1));
        m_presetDeleteButton->setDisabled(m_presetComboBox->currentData().isNull());
        connect(m_presetComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                [this](const int index) {
                    if (skipUpdateFlag)
                        return;
                    const auto data = m_presetComboBox->itemData(index);
                    const auto config = data.isNull()
                                            ? AudioExporter::predefinedPresets().at(index).second
                                            : AudioExporter::preset(data.toString());
                    m_presetDeleteButton->setDisabled(data.isNull());
                    m_presetSelectionIndex = index;
                    m_audioExporter->setConfig(config);
                    updateView();
                });
        connect(saveAsButton, &QAbstractButton::clicked, this, [this] {
            QString result = m_presetComboBox->currentText();
            while (true) {
                result = WindowDialogs::getText(this, {}, tr("Preset name"), {}, result);
                if (result.isEmpty())
                    return;
                if (AudioExporter::presets().contains(result)) {
                    if (WindowDialogs::question(
                            this, {},
                            tr("Preset \"%1\" already exists. Overwrite it?").arg(result)) ==
                        QMessageBox::Yes)
                        break;
                } else {
                    break;
                }
            }
            AudioExporter::addPreset(result, m_audioExporter->config());
            for (int i = 0; i < m_presetComboBox->count(); i++) {
                if (m_presetComboBox->itemData(i).toString() == result) {
                    m_presetComboBox->setCurrentIndex(i);
                    return;
                }
            }
            m_presetComboBox->addItem(result, result);
            m_presetComboBox->setCurrentIndex(m_presetComboBox->count() - 1);
        });
        connect(m_presetDeleteButton, &QAbstractButton::clicked, this, [this] {
            AudioExporter::removePreset(m_presetComboBox->currentData().toString());
            m_presetComboBox->removeItem(m_presetComboBox->currentIndex());
        });
        return card;
    }

    OptionListCard *AudioExportDialog::createMixerCard() {
        const auto card = new OptionListCard(tr("Mixing"));

        m_mixingOptionComboBox = new ComboBox;
        m_mixingOptionComboBox->setObjectName(QStringLiteral("audioExportMixing"));
        sizeComboToContent(m_mixingOptionComboBox);
        m_mixingOptionComboBox->addItems({
            tr("Mixed"),
            tr("Separated"),
            tr("Separated (through master track)"),
        });
        connect(m_mixingOptionComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                &AudioExportDialog::updateConfig);
        addRow(card, tr("&Mixing option"), m_mixingOptionComboBox);

        m_enableMuteSoloSwitch = new SwitchButton(true);
        m_enableMuteSoloSwitch->setObjectName(QStringLiteral("audioExportMuteSolo"));
        connect(m_enableMuteSoloSwitch, &SwitchButton::valueChanged, this,
                &AudioExportDialog::updateConfig);
        addRow(card, tr("Enable m&ute/solo"), m_enableMuteSoloSwitch);

        m_sourceComboBox = new ComboBox;
        m_sourceComboBox->setObjectName(QStringLiteral("audioExportSource"));
        sizeComboToContent(m_sourceComboBox);
        m_sourceComboBox->addItems({
            tr("All tracks"),
            tr("Selected tracks"),
            tr("Custom"),
        });
        m_sourceComboBox->setItemData(AudioExporterConfig::SO_Selected, 0, Qt::UserRole - 1);
        addRow(card, tr("&Source"), m_sourceComboBox);

        m_sourceListWidget = new QListWidget;
        m_sourceListWidget->setObjectName(QStringLiteral("audioExportTracks"));
        m_sourceListWidget->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_sourceListWidget->setMinimumHeight(180);
        OverlayScrollBar::install(m_sourceListWidget, Qt::Vertical);
        {
            // Animate mouse-wheel scrollbar movement with OutCubic; touchpad passes through
            auto *smoothScroller = new SmoothScroller(m_sourceListWidget);
            smoothScroller->attachTo(m_sourceListWidget);
        }
        for (const auto &trackName : projectTrackList()) {
            auto item = new QListWidgetItem(trackName);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(Qt::Unchecked);
            m_sourceListWidget->addItem(item);
        }
        connect(m_sourceListWidget, &QListWidget::itemChanged, this, [](QListWidgetItem *item) {
            item->setSelected(item->checkState() == Qt::Checked);
        });
        connect(m_sourceListWidget, &QListWidget::itemSelectionChanged, this, [this] {
            for (int i = 0; i < m_sourceListWidget->count(); i++) {
                const auto item = m_sourceListWidget->item(i);
                item->setCheckState(item->isSelected() ? Qt::Checked : Qt::Unchecked);
            }
        });
        connect(m_sourceListWidget, &QListWidget::itemSelectionChanged, this,
                &AudioExportDialog::updateConfig);
        connect(m_sourceComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                [this](const int index) {
                    if (index == AudioExporterConfig::SO_All) {
                        m_sourceListWidget->setDisabled(false);
                        m_sourceListWidget->selectAll();
                        m_sourceListWidget->setDisabled(true);
                    } else if (index == AudioExporterConfig::SO_Selected) {
                        m_sourceListWidget->setDisabled(false);
                        m_sourceListWidget->clearSelection();
                        for (const auto i : m_audioExporter->d_func()->selectedSources()) {
                            m_sourceListWidget->item(i)->setSelected(true);
                        }
                        m_sourceListWidget->setDisabled(true);
                    } else {
                        m_sourceListWidget->setDisabled(false);
                    }
                    updateConfig();
                });
        const auto tracksItem = new OptionsCardItem;
        tracksItem->setTitle(tr("Tracks"));
        tracksItem->setControlGap(controlGap);
        card->addItem(tracksItem);
        card->addFullWidthItem(m_sourceListWidget, false);
        return card;
    }

    OptionListCard *AudioExportDialog::createFormatCard() {
        const auto card = new OptionListCard(tr("Output Format"));

        m_fileTypeComboBox = new ComboBox;
        m_fileTypeComboBox->setObjectName(QStringLiteral("audioExportFileType"));
        sizeComboToContent(m_fileTypeComboBox);
        m_fileTypeComboBox->addItems({tr("WAV"), tr("FLAC"), tr("Ogg Vorbis"), tr("MP3")});
        connect(m_fileTypeComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                [this] {
                    updateFileNameSuffix();
                    repopulateEncoderParameter();
                    updateCompressionRow();
                    updateConfig();
                });
        addRow(card, tr("&Format"), m_fileTypeComboBox);

        m_formatSampleRateComboBox = new ComboBox;
        m_formatSampleRateComboBox->setObjectName(QStringLiteral("audioExportSampleRate"));
        sizeComboToContent(m_formatSampleRateComboBox);
        m_formatSampleRateComboBox->setEditable(true);
        m_formatSampleRateComboBox->setValidator(
            new QDoubleValidator(0.01, std::numeric_limits<double>::max(), 2,
                                 m_formatSampleRateComboBox));
        const QLocale locale;
        m_formatSampleRateComboBox->addItems(
            {locale.toString(8000), locale.toString(11025), locale.toString(12000),
             locale.toString(16000), locale.toString(22050), locale.toString(24000),
             locale.toString(32000), locale.toString(44100), locale.toString(48000),
             locale.toString(64000), locale.toString(88200), locale.toString(96000),
             locale.toString(128000), locale.toString(176400), locale.toString(192000),
             locale.toString(256000), locale.toString(352800), locale.toString(384000)});
        connect(m_formatSampleRateComboBox, &ComboBox::currentTextChanged, this, [this] {
            // The available MP3 bitrates follow the MPEG version of the sample
            // rate, so the encoder row has to follow it too.
            repopulateEncoderParameter();
            updateConfig();
        });
        addRow(card, tr("&Sample rate"), m_formatSampleRateComboBox);

        m_formatMonoComboBox = new ComboBox;
        m_formatMonoComboBox->setObjectName(QStringLiteral("audioExportChannel"));
        sizeComboToContent(m_formatMonoComboBox);
        m_formatMonoComboBox->addItems({tr("Mono"), tr("Stereo")});
        connect(m_formatMonoComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                &AudioExportDialog::updateConfig);
        addRow(card, tr("C&hannel"), m_formatMonoComboBox);

        m_encoderComboBox = new ComboBox;
        m_encoderComboBox->setObjectName(QStringLiteral("audioExportFormatOption"));
        sizeComboToContent(m_encoderComboBox);
        connect(m_encoderComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                &AudioExportDialog::updateConfig);
        connect(m_encoderComboBox, &ComboBox::currentTextChanged, this,
                &AudioExportDialog::updateConfig);
        m_encoderItem = addRow(card, tr("Bit &depth"), m_encoderComboBox);

        m_compressionComboBox = new ComboBox;
        m_compressionComboBox->setObjectName(QStringLiteral("audioExportCompression"));
        sizeComboToContent(m_compressionComboBox);
        for (int level = 0; level <= 8; ++level)
            m_compressionComboBox->addItem(QString::number(level), level);
        connect(m_compressionComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
                &AudioExportDialog::updateConfig);
        m_compressionItem = addRow(card, 
            tr("Compression &level"),
            tr("Trades file size against encoding time. The decoded audio is unaffected."),
            m_compressionComboBox);
        return card;
    }

    OptionListCard *AudioExportDialog::createOutputCard(const bool includeMixingOption) {
        const auto card = new OptionListCard(tr("Output File"));

        m_fileNameEdit = new LineEdit;
        m_fileNameEdit->setObjectName(QStringLiteral("audioExportFileName"));
        m_fileNameEdit->setPlaceholderText(m_audioExporter->d_func()->projectName());
        connect(m_fileNameEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
            if (skipUpdateFlag)
                return;
            // The format owns the extension, so a typed one would be duplicated
            // by the suffix next to the field.
            if (const auto stripped = strippedExtension(text); stripped != text) {
                const auto cursor =
                    std::max(0, m_fileNameEdit->cursorPosition() - int(text.size() - stripped.size()));
                const QSignalBlocker blocker(m_fileNameEdit);
                m_fileNameEdit->setText(stripped);
                m_fileNameEdit->setCursorPosition(cursor);
            }
            updateConfig();
        });
        auto *nameRow = new QWidget;
        const auto nameLayout = new QHBoxLayout(nameRow);
        nameLayout->setContentsMargins(0, 0, 0, 0);
        nameLayout->setSpacing(6);
        if (!advanced()) {
            // Without the template tools the field shares the free width one to one
            // with the gap in front of it.
            auto *gap = new QWidget(nameRow);
            gap->setMinimumWidth(controlGap);
            nameLayout->addWidget(gap, 1);
        }
        nameLayout->addWidget(m_fileNameEdit, 1);
        // The extension sits inside the field, so it stays out of the row layout
        // and never takes clicks away from the text.
        m_fileNameSuffixLabel = new QLabel(m_fileNameEdit);
        m_fileNameSuffixLabel->setObjectName(QStringLiteral("audioExportFileNameSuffix"));
        m_fileNameSuffixLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_fileNameSuffixLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_fileNameEdit->installEventFilter(this);
        if (advanced()) {
            auto *templateMenu = new QMenu(this);
            const auto addTemplateAction = [this, templateMenu](const QString &tag) {
                templateMenu->addAction(tag, this, [this, tag] { m_fileNameEdit->insert(tag); });
            };
            addTemplateAction(QStringLiteral("${projectName}"));
            addTemplateAction(QStringLiteral("${sampleRate}"));
            addTemplateAction(QStringLiteral("${today}"));
            addTemplateAction(QStringLiteral("${trackName}"));
            addTemplateAction(QStringLiteral("${trackIndex}"));
            auto *templateButton = new ToolButton(nameRow);
            templateButton->setObjectName(QStringLiteral("audioExportTemplateButton"));
            templateButton->setActionIcon(
                QStringLiteral(":/svg/icons/chevron_down_16_regular.svg"));
            templateButton->setToolTip(tr("Insert a template tag"));
            templateButton->setMenu(templateMenu);
            nameLayout->addWidget(templateButton);

            auto *templateHelpButton = new ToolButton(nameRow);
            templateHelpButton->setActionIcon(
                QStringLiteral(":/svg/icons/question_circle_16_regular.svg"));
            templateHelpButton->setObjectName(QStringLiteral("audioExportTemplateHelpButton"));
            templateHelpButton->setToolTip(
                tr("<p>Template tags in the file name are replaced with the corresponding "
                   "text:</p>"
                   "<ul>"
                   "<li><b>${projectName}</b>: the base name of the project file</li>"
                   "<li><b>${sampleRate}</b>: the sample rate of the export configuration</li>"
                   "<li><b>${today}</b>: today's date in \"yyyyMMdd\" format</li>"
                   "<li><b>${$}</b>: a single \"$\" character</li>"
                   "</ul>"
                   "<p>When the mixing option is not \"mixed\", the following tags are available "
                   "as well:</p>"
                   "<ul>"
                   "<li><b>${trackName}</b>: the name of the track</li>"
                   "<li><b>${trackIndex}</b>: the index of the track (starting from 1)</li>"
                   "</ul>"
                   "<p>The file extension follows the format and the track tags are appended "
                   "automatically unless the name already contains them.</p>"));
            nameLayout->addWidget(templateHelpButton);
        }
        const auto nameItem = addRow(card, tr("File &name"), nameRow, true);
        if (!advanced()) {
            // The row gap is the spacer inside the row, not the item margin.
            nameItem->setControlGap(0);
        }

        auto *directoryRow = new QWidget;
        const auto directoryLayout = new QHBoxLayout(directoryRow);
        directoryLayout->setContentsMargins(0, 0, 0, 0);
        directoryLayout->setSpacing(6);
        m_fileDirectoryEdit = new LineEdit;
        m_fileDirectoryEdit->setObjectName(QStringLiteral("audioExportDirectory"));
        m_fileDirectoryEdit->setPlaceholderText(
            m_audioExporter->d_func()->projectDirectory());
        directoryLayout->addWidget(m_fileDirectoryEdit, 1);
        auto *browseButton = new QPushButton(tr("&Browse..."));
        directoryLayout->addWidget(browseButton);
        connect(m_fileDirectoryEdit, &QLineEdit::textChanged, this,
                &AudioExportDialog::updateConfig);
        connect(browseButton, &QAbstractButton::clicked, this, &AudioExportDialog::browseFile);
        addRow(card, tr("Save &to"), directoryRow, true);

        if (includeMixingOption) {
            m_mixingOptionComboBox = new ComboBox;
            m_mixingOptionComboBox->setObjectName(QStringLiteral("audioExportMixing"));
            sizeComboToContent(m_mixingOptionComboBox);
            m_mixingOptionComboBox->addItems({
                tr("Mixed"),
                tr("Separated"),
                tr("Separated (through master track)"),
            });
            connect(m_mixingOptionComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged),
                    this, &AudioExportDialog::updateConfig);
            addRow(card, tr("&Mixing option"), m_mixingOptionComboBox);
        }

        m_fileNamePreviewLabel = new QLabel;
        m_fileNamePreviewLabel->setObjectName(QStringLiteral("audioExportFileNamePreview"));
        // One right-aligned line keeps the row at its natural height: a wrapped
        // label reports several lines before the row has its width, which leaves
        // the page taller than its content.
        m_fileNamePreviewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_fileNamePreviewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_fileNamePreviewLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        addRow(card, tr("Preview"), m_fileNamePreviewLabel, true);
        return card;
    }

    void AudioExportDialog::rebuildCards() {
        // The old page is detached and deleted once the new page is in place: its
        // controls emit change signals while they are destroyed, and those slots
        // expect the controls of the mode being built.
        if (auto *previousPage = m_cardsScroll->takeWidget()) {
            previousPage->disconnect(this);
            for (auto *child : previousPage->findChildren<QWidget *>())
                child->disconnect(this);
            previousPage->hide();
            previousPage->deleteLater();
        }
        m_presetCard = nullptr;
        m_mixerCard = nullptr;
        m_formatCard = nullptr;
        m_outputCard = nullptr;
        m_presetComboBox = nullptr;
        m_presetDeleteButton = nullptr;
        m_fileTypeComboBox = nullptr;
        m_formatSampleRateComboBox = nullptr;
        m_formatMonoComboBox = nullptr;
        m_encoderItem = nullptr;
        m_encoderComboBox = nullptr;
        m_encoderParameter = EncoderParameter::None;
        m_compressionItem = nullptr;
        m_compressionComboBox = nullptr;
        m_fileNameEdit = nullptr;
        m_fileNameSuffixLabel = nullptr;
        m_fileDirectoryEdit = nullptr;
        m_mixingOptionComboBox = nullptr;
        m_fileNamePreviewLabel = nullptr;
        m_enableMuteSoloSwitch = nullptr;
        m_sourceComboBox = nullptr;
        m_sourceListWidget = nullptr;

        auto *content = new QWidget;
        content->setObjectName(QStringLiteral("audioExportCardsContent"));
        const auto layout = new QVBoxLayout(content);
        layout->setContentsMargins(12, 0, 12, 12);
        layout->setSpacing(12);

        m_formatCard = createFormatCard();
        if (advanced()) {
            m_presetCard = createPresetCard();
            m_mixerCard = createMixerCard();
            m_outputCard = createOutputCard(false);

            layout->addWidget(m_presetCard);
            const auto columns = new QHBoxLayout;
            columns->setSpacing(12);
            const auto leftColumn = new QVBoxLayout;
            leftColumn->setSpacing(12);
            // The card keeps its natural height. Stretching it would spread its
            // rows, so they would drift down as the dialog grows.
            leftColumn->addWidget(m_mixerCard);
            leftColumn->addStretch();
            const auto rightColumn = new QVBoxLayout;
            rightColumn->setSpacing(12);
            rightColumn->addWidget(m_formatCard);
            rightColumn->addWidget(m_outputCard);
            rightColumn->addStretch();
            // Both columns share the width evenly.
            columns->addLayout(leftColumn, 1);
            columns->addLayout(rightColumn, 1);
            layout->addLayout(columns);
            layout->addStretch();
        } else {
            m_outputCard = createOutputCard(true);
            layout->addWidget(m_formatCard);
            layout->addWidget(m_outputCard);
            if (m_advancedLink) {
                auto *linkRow = new QHBoxLayout;
                linkRow->addWidget(m_advancedLink);
                linkRow->addStretch();
                layout->addLayout(linkRow);
            }
            layout->addStretch();
        }

        m_cardsScroll->setWidget(content);
    }

    void AudioExportDialog::showEvent(QShowEvent *event) {
        Dialog::showEvent(event);
        // The page geometry is only real once the window is shown.
        fitToContent();
    }

    void AudioExportDialog::fitToContent() {
        // QWidget::adjustSize() caps the window at two thirds of the screen and
        // relies on size hints that ignore the page inside the scroll area, which
        // would clip the last card. The page carries the side padding, so the page
        // width sets the window width, and the page minimum becomes the window
        // minimum so no translation can clip the cards.
        if (!m_cardsScroll || !m_cardsScroll->widget() || !m_cardsScroll->widget()->layout())
            return;
        const auto *pageLayout = m_cardsScroll->widget()->layout();
        const auto desktop = screen() != nullptr ? screen()->availableGeometry() : QRect();
        const auto maxWidth = desktop.isValid() ? desktop.width() - 80 : 100000;
        const auto maxHeight = desktop.isValid() ? int(desktop.height() * 0.9) : 100000;
        // The page fills the body width, so only the body margins and the frame
        // separate the window width from the page width. Measuring the live
        // geometry instead would read the default window size on the first fit.
        const auto *bodyLayout = body()->layout();
        const auto bodyMargins = bodyLayout ? bodyLayout->contentsMargins() : QMargins();
        const auto frameWidth = 2 * m_cardsScroll->frameWidth();
        const auto chromeWidth = bodyMargins.left() + bodyMargins.right() + frameWidth;
        // The simple variant has few rows, the advanced one holds two columns side
        // by side.
        constexpr int simpleWidth = 512;
        constexpr int advancedWidth = 1000;
        // Wrapped labels report more lines before the page has its final width, so
        // measure again after each resize and stop once the size stops changing.
        auto previous = QSize();
        for (int pass = 0; pass < 4; ++pass) {
            layout()->activate();
            const auto pageMinimum = pageLayout->totalMinimumSize();
            const auto pageSize = pageLayout->totalSizeHint().expandedTo(pageMinimum);
            const auto pageWidth = advanced()
                                       ? std::max(advancedWidth, pageMinimum.width())
                                       : std::max(simpleWidth, pageMinimum.width());
            setMinimumWidth(std::min(chromeWidth + pageMinimum.width(), maxWidth));
            const auto targetWidth = std::min(chromeWidth + pageWidth, maxWidth);
            const auto targetHeight =
                std::min(height() - m_cardsScroll->height() + pageSize.height() + frameWidth,
                         maxHeight);
            const QSize target(targetWidth, targetHeight);
            if (size() == target || pass == 3)
                break;
            if (target == previous)
                return;
            previous = target;
            resize(target);
        }
    }

    void AudioExportDialog::repopulateEncoderParameter() {
        if (!m_encoderItem || !m_encoderComboBox || !m_fileTypeComboBox)
            return;
        const auto config = m_audioExporter->config();
        const auto fileType =
            static_cast<AudioExporterConfig::FileType>(m_fileTypeComboBox->currentIndex());
        const auto sampleRate =
            QLocale().toDouble(m_formatSampleRateComboBox->currentText());
        const auto previousSkip = skipUpdateFlag;
        skipUpdateFlag = true;
        m_encoderComboBox->clear();
        if (fileType == AudioExporterConfig::FT_Mp3) {
            m_encoderParameter = EncoderParameter::Bitrate;
            m_encoderItem->setTitle(tr("Bit &rate"));
            m_encoderComboBox->setEditable(false);
            m_encoderComboBox->setValidator(nullptr);
            for (const auto bitrate : AudioExporterConfig::mp3BitratesForSampleRate(sampleRate))
                m_encoderComboBox->addItem(tr("%1 kbps").arg(bitrate), bitrate);
            const auto selected =
                AudioExporterConfig::mp3BitrateForSampleRate(config.formatBitrate(), sampleRate);
            m_encoderComboBox->setCurrentIndex(
                std::max(0, m_encoderComboBox->findData(selected)));
        } else if (fileType == AudioExporterConfig::FT_OggVorbis) {
            m_encoderParameter = EncoderParameter::Quality;
            m_encoderItem->setTitle(tr("&Quality"));
            m_encoderComboBox->setEditable(true);
            m_encoderComboBox->setValidator(m_qualityValidator);
            if (auto *lineEdit = m_encoderComboBox->lineEdit()) {
                connect(lineEdit, &QLineEdit::editingFinished, this,
                        &AudioExportDialog::commitEncoderText, Qt::UniqueConnection);
            }
            for (int quality = 0; quality <= 10; ++quality)
                m_encoderComboBox->addItem(QString::number(quality), quality * 10);
            m_encoderComboBox->setCurrentIndex(std::clamp(config.formatQuality() / 10, 0, 10));
        } else {
            m_encoderParameter = EncoderParameter::BitDepth;
            m_encoderItem->setTitle(tr("Bit &depth"));
            m_encoderComboBox->setEditable(false);
            m_encoderComboBox->setValidator(nullptr);
            const auto options = AudioExporterConfig::formatOptionsOfType(fileType);
            m_encoderComboBox->addItems(options);
            m_encoderComboBox->setCurrentIndex(
                std::clamp(config.formatOption(), 0, std::max(0, int(options.size()) - 1)));
        }
        skipUpdateFlag = previousSkip;
    }

    void AudioExportDialog::commitEncoderText() {
        if (!m_encoderComboBox || m_encoderParameter != EncoderParameter::Quality)
            return;
        bool ok = false;
        auto quality = m_encoderComboBox->currentText().toInt(&ok);
        quality = ok ? std::clamp(quality, 0, 10) : m_audioExporter->config().formatQuality() / 10;
        const auto previousSkip = skipUpdateFlag;
        skipUpdateFlag = true;
        m_encoderComboBox->setCurrentIndex(std::clamp(quality, 0, 10));
        skipUpdateFlag = previousSkip;
        updateConfig();
    }

    void AudioExportDialog::updateCompressionRow() {
        if (!m_compressionItem || !m_formatCard || !m_fileTypeComboBox)
            return;
        m_formatCard->setItemVisible(
            m_compressionItem,
            m_fileTypeComboBox->currentIndex() == AudioExporterConfig::FT_Flac);
    }

    void AudioExportDialog::updateFileNameSuffix() {
        if (!m_fileNameSuffixLabel || !m_fileTypeComboBox)
            return;
        m_fileNameSuffixLabel->setText(
            QLatin1Char('.') +
            AudioExporterConfig::extensionOfType(
                static_cast<AudioExporterConfig::FileType>(m_fileTypeComboBox->currentIndex())));
        // The label is an overlay inside the field: keep it on the right edge and
        // reserve its width so the text stops before it.
        constexpr int edgeInset = 8;
        const auto suffixWidth = m_fileNameSuffixLabel->sizeHint().width();
        m_fileNameSuffixLabel->setGeometry(m_fileNameEdit->width() - edgeInset - suffixWidth, 0,
                                           suffixWidth, m_fileNameEdit->height());
        m_fileNameEdit->setTextMargins(0, 0, edgeInset + suffixWidth, 0);
    }

    bool AudioExportDialog::eventFilter(QObject *watched, QEvent *event) {
        if (watched == m_fileNameEdit && event->type() == QEvent::Resize)
            updateFileNameSuffix();
        return Dialog::eventFilter(watched, event);
    }

    QString AudioExportDialog::composedFileName() const {
        auto base = m_fileNameEdit ? strippedExtension(m_fileNameEdit->text().trimmed())
                                   : QString();
        if (base.isEmpty())
            base = QStringLiteral("${projectName}");
        const auto mixing =
            m_mixingOptionComboBox
                ? static_cast<AudioExporterConfig::MixingOption>(m_mixingOptionComboBox->currentIndex())
                : m_audioExporter->config().mixingOption();
        if (mixing != AudioExporterConfig::MO_Mixed &&
            !base.contains(QStringLiteral("${trackName}")) &&
            !base.contains(QStringLiteral("${trackIndex}")))
            base += trackTagSuffix;
        const auto fileType =
            m_fileTypeComboBox
                ? static_cast<AudioExporterConfig::FileType>(m_fileTypeComboBox->currentIndex())
                : m_audioExporter->config().fileType();
        return base + QLatin1Char('.') + AudioExporterConfig::extensionOfType(fileType);
    }

    void AudioExportDialog::updatePreview() {
        if (!m_fileNamePreviewLabel)
            return;
        const auto fileList = m_audioExporter->dryRun();
        if (fileList.isEmpty()) {
            m_fileNamePreviewLabel->clear();
            return;
        }
        const auto firstFile = QFileInfo(fileList.at(0)).filePath();
        const auto text = fileList.size() == 1
                              ? firstFile
                              : tr("%1 and %2 files").arg(firstFile).arg(fileList.size());
        m_fileNamePreviewLabel->setText(text);
        // The row clips a long path, so the tooltip carries the whole text.
        m_fileNamePreviewLabel->setToolTip(text);
    }

    void AudioExportDialog::updateWarningCard() {
        if (!m_warningCard || !m_warningLabel)
            return;
        const auto warnings = AudioExporter::warningText(m_audioExporter->warning());
        QStringList lines;
        for (const auto &warning : warnings)
            lines.append(warning);
        m_warningLabel->setText(lines.join(QLatin1Char('\n')));
        m_warningCard->setVisible(!lines.isEmpty());
    }

    QStringList AudioExportDialog::projectTrackList() {
        const auto tracks = &appModel->tracks();
        QStringList list;
        for (int i = 0; i < tracks->size(); i++) {
            list.append(tracks->at(i)->name());
        }
        return list;
    }

    void AudioExportDialog::browseFile() {
        const auto startDirectory =
            QDir(m_audioExporter->d_func()->projectDirectory())
                .absoluteFilePath(m_fileDirectoryEdit->text());
        const auto directory =
            WindowDialogs::getExistingDirectory(this, tr("Select Output Folder"), startDirectory);
        if (directory.isEmpty())
            return;
        const auto canonical = QFileInfo(directory).canonicalFilePath();
        m_fileDirectoryEdit->setText(canonical.isEmpty() ? directory : canonical);
    }

    void AudioExportDialog::showDryRunResult() {
        QDialog dlg(this);
        dlg.setWindowModality(Qt::WindowModal);
        const auto layout = new QVBoxLayout;
        const auto fileListGroupBox = new QGroupBox(tr("File List"));
        const auto fileListLayout = new QVBoxLayout;
        const auto fileListWidget = new QListWidget;
        fileListWidget->setSelectionMode(QAbstractItemView::NoSelection);
        auto fileList = m_audioExporter->dryRun();
        QHash<QString, int> fileListCountDict;
        for (const auto &file : fileList) {
            fileListCountDict[file]++;
        }
        for (const auto &file : fileList) {
            const auto item = new QListWidgetItem;
            item->setText(file);
            AudioExporter::Warning fileWarning;
            if (QFileInfo::exists(file) && QFileInfo(file).isFile()) {
                fileWarning |= AudioExporter::W_WillOverwrite;
            }
            if (fileListCountDict.value(file) > 1) {
                fileWarning |= AudioExporter::W_DuplicatedFile;
            }
            if (fileWarning) {
                item->setIcon(style()->standardIcon(QStyle::SP_MessageBoxWarning));
                item->setToolTip(AudioExporter::warningText(fileWarning).join('\n'));
            }
            fileListWidget->addItem(item);
        }
        fileListLayout->addWidget(fileListWidget);
        fileListGroupBox->setLayout(fileListLayout);
        layout->addWidget(fileListGroupBox);
        if (m_audioExporter->warning()) {
            const auto warningGroupBox = new QGroupBox(tr("Warnings"));
            const auto warningLayout = new QVBoxLayout;
            const auto warningWidget = new QListWidget;
            warningWidget->setWordWrap(true);
            warningWidget->setSelectionMode(QAbstractItemView::NoSelection);
            for (const auto &warning : AudioExporter::warningText(m_audioExporter->warning())) {
                const auto item = new QListWidgetItem;
                item->setText(warning);
                item->setIcon(style()->standardIcon(QStyle::SP_MessageBoxWarning));
                warningWidget->addItem(item);
            }
            warningLayout->addWidget(warningWidget);
            warningGroupBox->setLayout(warningLayout);
            layout->addWidget(warningGroupBox);
        }
        const auto buttonLayout = new QHBoxLayout();
        const auto okButton = new QPushButton(tr("OK"));
        buttonLayout->addStretch();
        buttonLayout->addWidget(okButton);
        layout->addLayout(buttonLayout);
        dlg.setLayout(layout);
        connect(okButton, &QAbstractButton::clicked, &dlg, &QDialog::accept);
        dlg.setWindowTitle(tr("Dry Run"));
        dlg.setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        dlg.resize(600, 400);
        WindowDialogs::exec(dlg);
    }

    void AudioExportDialog::updateConfig() {
        if (skipUpdateFlag)
            return;
        auto config = m_audioExporter->config();
        if (m_fileNameEdit)
            config.setFileName(composedFileName());
        if (m_fileDirectoryEdit)
            config.setFileDirectory(m_fileDirectoryEdit->text());
        if (m_fileTypeComboBox)
            config.setFileType(static_cast<AudioExporterConfig::FileType>(
                m_fileTypeComboBox->currentIndex()));
        if (m_formatMonoComboBox)
            config.setFormatMono(m_formatMonoComboBox->currentIndex() == 0);
        if (m_formatSampleRateComboBox)
            config.setFormatSampleRate(
                QLocale().toDouble(m_formatSampleRateComboBox->currentText()));
        if (m_encoderComboBox && m_encoderParameter != EncoderParameter::None) {
            switch (m_encoderParameter) {
                case EncoderParameter::BitDepth:
                    config.setFormatOption(m_encoderComboBox->currentIndex());
                    break;
                case EncoderParameter::Quality: {
                    bool ok = false;
                    const auto quality = m_encoderComboBox->currentText().toInt(&ok);
                    if (ok)
                        config.setFormatQuality(std::clamp(quality, 0, 10) * 10);
                    break;
                }
                case EncoderParameter::Bitrate:
                    config.setFormatBitrate(m_encoderComboBox->currentData().toInt());
                    break;
                case EncoderParameter::None:
                    break;
            }
        }
        if (m_compressionComboBox)
            config.setFormatCompression(m_compressionComboBox->currentData().toInt());
        if (m_mixingOptionComboBox)
            config.setMixingOption(static_cast<AudioExporterConfig::MixingOption>(
                m_mixingOptionComboBox->currentIndex()));
        if (m_enableMuteSoloSwitch)
            config.setMuteSoloEnabled(m_enableMuteSoloSwitch->value());
        if (m_sourceComboBox && m_sourceListWidget) {
            const auto sourceOption = static_cast<AudioExporterConfig::SourceOption>(
                m_sourceComboBox->currentIndex());
            config.setSourceOption(sourceOption);
            QList<int> sourceList;
            // Exporting every track needs no explicit list, which also keeps the
            // configuration identical to the one the simple mode produces.
            if (sourceOption != AudioExporterConfig::SO_All) {
                for (int i = 0; i < m_sourceListWidget->count(); i++) {
                    if (m_sourceListWidget->item(i)->isSelected())
                        sourceList.append(i);
                }
            }
            config.setSource(sourceList);
        } else {
            // The simple mode always exports every track.
            config.setSourceOption(AudioExporterConfig::SO_All);
            config.setSource({});
        }
        config.setTimeRange(AudioExporterConfig::TR_All);

        m_audioExporter->setConfig(config);
        updateWarningCard();
        updatePreview();
    }

    void AudioExportDialog::updateView() {
        if (!m_fileNameEdit)
            return;
        skipUpdateFlag = true;
        const auto config = m_audioExporter->config();
        auto fileName = strippedExtension(config.fileName());
        if (fileName.endsWith(trackTagSuffix))
            fileName.chop(trackTagSuffix.size());
        // The simple variant has no template support: the remembered project-name
        // template reads as an empty field whose placeholder names the project.
        if (!advanced() && fileName == QLatin1String("${projectName}"))
            fileName.clear();
        m_fileNameEdit->setText(fileName);
        m_fileDirectoryEdit->setText(config.fileDirectory());
        m_fileTypeComboBox->setCurrentIndex(config.fileType());
        m_formatMonoComboBox->setCurrentIndex(config.formatMono() ? 0 : 1);
        const QLocale locale;
        m_formatSampleRateComboBox->setCurrentText(locale.toString(config.formatSampleRate()));
        if (m_mixingOptionComboBox)
            m_mixingOptionComboBox->setCurrentIndex(config.mixingOption());
        if (m_enableMuteSoloSwitch)
            m_enableMuteSoloSwitch->setValue(config.isMuteSoloEnabled());
        if (m_sourceComboBox)
            m_sourceComboBox->setCurrentIndex(config.sourceOption() ==
                                                      AudioExporterConfig::SO_Selected
                                                  ? AudioExporterConfig::SO_Custom
                                                  : config.sourceOption());
        if (m_sourceListWidget) {
            m_sourceListWidget->setDisabled(false);
            for (int i = 0; i < m_sourceListWidget->count(); i++) {
                m_sourceListWidget->item(i)->setSelected(config.source().contains(i) ||
                                                         config.sourceOption() ==
                                                             AudioExporterConfig::SO_All);
            }
            if (config.sourceOption() == AudioExporterConfig::SO_All)
                m_sourceListWidget->setDisabled(true);
        }
        if (m_compressionComboBox)
            m_compressionComboBox->setCurrentIndex(std::clamp(config.formatCompression(), 0, 8));
        repopulateEncoderParameter();
        updateFileNameSuffix();
        updateCompressionRow();
        skipUpdateFlag = false;
        updateConfig();
    }

    void AudioExportDialog::initializeStateMachine() {
        m_stateMachine = new QStateMachine(this);
        const auto configuringState = new QState(m_stateMachine);
        const auto runningState = new QState(m_stateMachine);
        const auto canceledState = new QState(m_stateMachine);

        m_stateMachine->setInitialState(configuringState);
        configuringState->addTransition(this, &AudioExportDialog::exportStarted, runningState);
        runningState->addTransition(this, &AudioExportDialog::exportFinished, configuringState);
        runningState->addTransition(this, &AudioExportDialog::exportFailed, configuringState);
        runningState->addTransition(this, &AudioExportDialog::exportCanceled, canceledState);
        canceledState->addTransition(this, &AudioExportDialog::exportDismissed, configuringState);

        connect(runningState, &QState::entered, this, &QWidget::hide);
        connect(canceledState, &QState::entered, this, [this] {
            Toast::show(tr("Export canceled"));
            m_exportOutcome = ExportOutcome::None;
            showConfiguration();
            emit exportDismissed();
        });
        m_stateMachine->start();
    }

    void AudioExportDialog::showConfiguration() {
        const auto *runtime = AppContext::instance<Automation::CoreRuntime>();
        if (!runtime || runtime->documentVersion().documentId != m_documentId) {
            reject();
            return;
        }
        updateView();
        setWindowModality(Qt::WindowModal);
        open();
        raise();
        activateWindow();
    }

    void AudioExportDialog::runExport() {
        const auto warning = m_audioExporter->warning();
        if (warning & AudioExporter::W_LossyFormat) {
            if (!askWarningBeforeExport(AudioExporter::W_LossyFormat, true))
                return;
        }
        if (warning & AudioExporter::W_UnrecognizedTemplate) {
            if (!askWarningBeforeExport(AudioExporter::W_UnrecognizedTemplate, true))
                return;
        }
        if (warning & AudioExporter::W_NoFile) {
            if (!askWarningBeforeExport(AudioExporter::W_NoFile))
                return;
        }
        if (warning & AudioExporter::W_WillOverwrite) {
            if (!askWarningBeforeExport(AudioExporter::W_WillOverwrite))
                return;
        }
        if (warning & AudioExporter::W_DuplicatedFile) {
            if (!askWarningBeforeExport(AudioExporter::W_DuplicatedFile))
                return;
        }

        m_exportedFiles = m_audioExporter->dryRun();
        m_exportOutcome = ExportOutcome::None;
        auto *owner = parentWidget() ? parentWidget()->window() : this;
        const auto progressDialog = new AudioExportProgressDialog(m_audioExporter, owner);
        progressDialog->setAttribute(Qt::WA_ShowWithoutActivating);
        progressDialog->setAttribute(Qt::WA_DeleteOnClose);
        m_progressDialog = progressDialog;

        connect(progressDialog, &AudioExportProgressDialog::cancelRequested, this,
                [this] { m_audioExporter->cancel(); });
        connect(progressDialog, &AudioExportProgressDialog::openFolderRequested, progressDialog,
                [](const QStringList &files) { ShellUtils::revealFiles(files); });
        connect(progressDialog, &AudioExportProgressDialog::dismissed, this,
                &AudioExportDialog::handleProgressDismissed);

        emit exportStarted();
        progressDialog->show();
        m_audioExporter->start([this, progressDialog](AudioExporter::Result ret) {
            m_audioExporter->cleanUp();
            saveExporterSettings();
            if (ret == AudioExporter::R_Ok)
                saveLastConfiguration();

            if (!m_progressDialog || m_progressDialog != progressDialog)
                return;

            switch (ret) {
                case AudioExporter::R_Ok:
                    m_exportOutcome = ExportOutcome::Succeeded;
                    progressDialog->showSuccess(m_exportedFiles);
                    emit exportFinished();
                    break;
                case AudioExporter::R_Abort:
                    m_progressDialog = nullptr;
                    progressDialog->dismissAfterCancellation();
                    emit exportCanceled();
                    break;
                case AudioExporter::R_Fail:
                    m_exportOutcome = ExportOutcome::Failed;
                    progressDialog->showFailure(m_audioExporter->errorString());
                    emit exportFailed();
                    break;
            }
        });
    }

    void AudioExportDialog::handleProgressDismissed() {
        const auto outcome = m_exportOutcome;
        m_exportOutcome = ExportOutcome::None;
        m_progressDialog = nullptr;
        emit exportDismissed();

        const auto keepOpen = m_keepOpenCheckBox && m_keepOpenCheckBox->isChecked();
        if (outcome == ExportOutcome::Succeeded && !keepOpen) {
            accept();
        } else {
            showConfiguration();
        }
    }

    void AudioExportDialog::saveExporterSettings() const {
        if (!m_presetComboBox)
            return;
        const auto currentData = m_presetComboBox->currentData();
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
            const auto snapshot = runtime->settings().getSettings();
            if (snapshot) {
                auto settings = snapshot.get().audio;
                settings.currentAudioExporterPresetIsName = !currentData.isNull();
                settings.currentAudioExporterPreset = currentData.toString();
                settings.legacyAudioExporterPresetIndex = m_presetComboBox->currentIndex();
                runtime->settings().updateAudio({}, settings);
            }
        }
    }

    void AudioExportDialog::saveLastConfiguration() const {
        AudioSettings::setAudioExporterLastConfig(m_audioExporter->config().toVariantMap());
    }

    bool AudioExportDialog::askWarningBeforeExport(const AudioExporter::Warning warning,
                                                   const bool canIgnored) {
        if (AudioSettings::audioExporterIgnoredWarningFlag() & warning)
            return true;
        MessageDialog dialog(
            tr("Warning"),
            AudioExporter::warningText(warning)[0] + "\n\n" + tr("Continue to export?"), this);
        constexpr int continueButtonId = 0;
        dialog.setWindowModality(Qt::WindowModal);
        constexpr int cancelButtonId = 1;
        dialog.addAccentButton(tr("Continue"), continueButtonId, QDialogButtonBox::AcceptRole);
        dialog.addButton(tr("Cancel"), cancelButtonId, QDialogButtonBox::RejectRole);
        if (canIgnored)
            dialog.addCheckBox(tr("Don't ask again"));
        if (dialog.exec() == continueButtonId) {
            if (canIgnored && dialog.isCheckBoxChecked())
                AudioSettings::setAudioExporterIgnoredWarningFlag(
                    AudioSettings::audioExporterIgnoredWarningFlag() | warning);
            return true;
        }
        return false;
    }

}
