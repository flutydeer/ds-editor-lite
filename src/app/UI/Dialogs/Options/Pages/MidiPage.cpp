#include "MidiPage.h"
#include <lite/GUI/Utils/WindowDialogs.h>

#include <iterator>

#include <QBoxLayout>
#include <QEvent>
#include <QFontMetrics>
#include <QHash>
#include <QLabel>
#include <QPainter>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyleOption>
#include <QToolButton>

#include "UI/Controls/EnvelopeCurveView.h"
#include "UI/Controls/HorizontalPianoKeyboardView.h"

#include "Utils/Decibellinearizer.h"
#include <lite/GUI/Controls/CardView.h>
#include <lite/GUI/Controls/ComboBox.h>
#include <lite/GUI/Controls/OptionListCard.h>
#include <lite/GUI/Controls/OptionsCard.h>
#include <lite/GUI/Controls/OptionsCardItem.h>
#include <lite/GUI/Controls/SvsExpressionDoubleSpinBox.h>
#include <lite/GUI/Controls/SvsExpressionSpinBox.h>
#include <lite/GUI/Controls/SvsSeekbar.h>
#include <lite/GUI/Controls/ToolButton.h>
#include <lite/GUI/Controls/WheelEventPolicy.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/IconUtils.h>

#include <Modules/Audio/AudioSettings.h>
#include <Modules/Audio/AudioSystem.h>
#include <Modules/Audio/subsystem/MidiSystem.h>
#include <Modules/Audio/utils/AudioHelpers.h>
#include <Modules/Audio/utils/MidiInputNoteMonitor.h>
#include <Modules/Audio/utils/MidiPortList.h>
#include <Modules/Audio/utils/SettingPagesSynthHelper.h>

namespace {
    // The tiles follow the generator order of the synthesizer, so the index of
    // a tile is also the value stored in the settings.
    struct WaveformTile {
        const char *objectName;
        const char *iconPath;
    };

    constexpr WaveformTile waveformTiles[] = {
        {"midiWaveSine",     ":/svg/icons/wave_sine.svg"    },
        {"midiWaveSquare",   ":/svg/icons/wave_square.svg"  },
        {"midiWaveTriangle", ":/svg/icons/wave_triangle.svg"},
        {"midiWaveSawtooth", ":/svg/icons/wave_sawtooth.svg"},
    };

    constexpr auto waveIconSize = QSize(46, 22);
    constexpr int parameterValueWidth = 92;
    constexpr int amplitudeSliderWidth = 150;

    struct WaveIconColors {
        QColor off;
        QColor on;

        [[nodiscard]] bool isValid() const {
            return off.isValid() && on.isValid();
        }
    };

    WaveIconColors waveIconColors() {
        const auto *theme = ThemeManager::instance();
        if (!theme)
            return {};
        return {theme->semanticColor(QStringLiteral("icon.secondary")),
                theme->semanticColor(QStringLiteral("accent.default"))};
    }

    // Draws the icon and the tile name as one block. The text-under-icon layout
    // of the style pins the icon to the top of the button and centers the text in
    // the remaining height, so the gap between them grows with the tile height.
    //
    // The waveform is a thin stroke, so it renders its own pixmaps at the device
    // pixel ratio of the screen. A QIcon only carries 1x and 2x pixmaps, and
    // QIcon::pixmap() resamples the 2x one on a 1.25x screen, which softens the
    // stroke into a double edge.
    class WaveformTileButton : public QToolButton {
    public:
        using QToolButton::QToolButton;

        void setWaveIcon(const QString &svgPath, const QColor &offColor, const QColor &onColor) {
            m_svgPath = svgPath;
            m_offColor = offColor;
            m_onColor = onColor;
            m_pixmapsDevicePixelRatio = 0;
            update();
        }

    protected:
        void paintEvent(QPaintEvent *) override {
            QStyleOptionToolButton panelOption;
            initStyleOption(&panelOption);
            panelOption.text.clear();
            panelOption.icon = {};
            QPainter painter(this);
            style()->drawPrimitive(QStyle::PE_PanelButtonTool, &panelOption, &painter, this);

            const auto &pixmap = wavePixmap();
            const auto pixmapSize = pixmap.deviceIndependentSize().toSize();
            const QFontMetrics metrics(font());
            constexpr int iconTextGap = 4;
            const int blockHeight = pixmapSize.height() + iconTextGap + metrics.height();
            const int top = (height() - blockHeight) / 2;

            painter.drawPixmap(QPoint((width() - pixmapSize.width()) / 2, top), pixmap);

            painter.setPen(palette().color(QPalette::ButtonText));
            painter.drawText(
                QRect(0, top + pixmapSize.height() + iconTextGap, width(), metrics.height()),
                Qt::AlignHCenter | Qt::AlignTop, text());
        }

    private:
        const QPixmap &wavePixmap() const {
            const auto devicePixelRatio = devicePixelRatioF();
            if (m_pixmapsDevicePixelRatio != devicePixelRatio) {
                m_offPixmap = IconUtils::renderTintedSvgPixmap(m_svgPath, waveIconSize, m_offColor,
                                                               devicePixelRatio);
                m_onPixmap = IconUtils::renderTintedSvgPixmap(m_svgPath, waveIconSize, m_onColor,
                                                              devicePixelRatio);
                m_pixmapsDevicePixelRatio = devicePixelRatio;
            }
            return isChecked() ? m_onPixmap : m_offPixmap;
        }

        QString m_svgPath;
        QColor m_offColor;
        QColor m_onColor;
        mutable QPixmap m_offPixmap;
        mutable QPixmap m_onPixmap;
        mutable qreal m_pixmapsDevicePixelRatio = 0;
    };
}

QWidget *MidiPage::createContentWidget() {
    const auto widget = new QWidget;
    m_synthHelper = new SettingPageSynthHelper(this);
    const auto mainLayout = new QVBoxLayout;
    mainLayout->setContentsMargins({});

    m_deviceComboBox = new ComboBox;
    m_inputCard = new OptionListCard(tr("MIDI Input"));
    m_deviceItem = m_inputCard->addItem(tr("&Device"), m_deviceComboBox);
    mainLayout->addWidget(m_inputCard);

    // The synthesizer card holds the waveform selector, the envelope and the
    // envelope values. The amplitude stays in the card head, next to the button
    // that restores the defaults.
    m_synthesizerCard = new OptionsCard;
    m_synthesizerCard->setTitle(tr("Synthesizer"));

    m_amplitudeSlider = new SVS::SeekBar;
    m_amplitudeSlider->setFixedWidth(amplitudeSliderWidth);
    m_amplitudeSlider->setDefaultValue(
        DecibelLinearizer::decibelToLinearValue(AudioSettings::MidiSynthesizerDefaults::Amplitude));
    m_amplitudeSlider->setRange(DecibelLinearizer::decibelToLinearValue(-96),
                                DecibelLinearizer::decibelToLinearValue(0));
    // The active track runs from this start value to the handle and defaults to
    // 0. The gain range ends at 0 dB, so the fill has to start at the minimum to
    // run from the left end of the track.
    m_amplitudeSlider->setTrackActiveStartValue(m_amplitudeSlider->minimum());
    m_amplitudeSpinBox = new SVS::ExpressionDoubleSpinBox;
    m_amplitudeSpinBox->setObjectName("midiAmplitude");
    m_amplitudeSpinBox->setDecimals(1);
    m_amplitudeSpinBox->setRange(-96, 0);
    m_amplitudeSpinBox->setSpecialValueText("-INF");
    m_amplitudeSpinBox->setFixedWidth(parameterValueWidth);
    // Prevent accidental value changes while scrolling the settings page.
    m_amplitudeSpinBox->setWheelEventPolicy(WheelEventPolicy::Consume);
    m_amplitudeSpinBox->setFocusPolicy(Qt::StrongFocus);

    m_amplitudeLabel = new QLabel(tr("Amplitude"));
    m_amplitudeLabel->setObjectName("midiParamLabel");
    const auto amplitudeUnit = new QLabel(QStringLiteral("dB"));
    amplitudeUnit->setObjectName("midiParamUnit");

    const auto amplitudeCluster = new QWidget;
    const auto amplitudeLayout = new QHBoxLayout(amplitudeCluster);
    amplitudeLayout->setContentsMargins({});
    amplitudeLayout->setSpacing(6);
    amplitudeLayout->addWidget(m_amplitudeLabel, 0, Qt::AlignVCenter);
    amplitudeLayout->addWidget(m_amplitudeSlider, 0, Qt::AlignVCenter);
    amplitudeLayout->addWidget(m_amplitudeSpinBox, 0, Qt::AlignVCenter);
    amplitudeLayout->addWidget(amplitudeUnit, 0, Qt::AlignVCenter);
    m_synthesizerCard->addTitleWidget(amplitudeCluster);

    m_resetButton = new ToolButton;
    m_resetButton->setObjectName("midiSynthReset");
    m_resetButton->setFixedSize(26, 26);
    m_resetButton->setActionIcon(QStringLiteral(":/svg/icons/arrow_undo_16_regular.svg"));
    m_resetButton->setToolTip(tr("Restore defaults"));
    m_synthesizerCard->addTitleWidget(m_resetButton);
    connect(m_resetButton, &QPushButton::clicked, this, &MidiPage::resetSynthesizer);

    const auto bodyLayout = new QVBoxLayout;
    bodyLayout->setContentsMargins(10, 10, 10, 10);
    bodyLayout->setSpacing(12);

    const auto waveRow = new QWidget;
    const auto waveLayout = new QHBoxLayout(waveRow);
    waveLayout->setContentsMargins({});
    waveLayout->setSpacing(8);
    for (int generator = 0; generator < static_cast<int>(std::size(waveformTiles)); ++generator) {
        const auto tile = new WaveformTileButton;
        tile->setObjectName(QString::fromLatin1(waveformTiles[generator].objectName));
        tile->setProperty("midiWaveTile", true);
        tile->setCheckable(true);
        tile->setAutoExclusive(true);
        // The style still lays out the size hint of a text-under-icon button; the
        // tile paints its own icon below.
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        // Buttons default to a fixed width, which would leave the row centered
        // around its content instead of filling the card.
        tile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        tile->setFocusPolicy(Qt::StrongFocus);
        waveLayout->addWidget(tile, 1);
        m_waveTiles.append(tile);
        connect(tile, &QToolButton::toggled, this, [this, generator](const bool checked) {
            if (checked)
                m_synthHelper->setGenerator(generator);
        });
    }
    bodyLayout->addWidget(waveRow);

    m_envelopeView = new EnvelopeCurveView;
    m_envelopeView->setObjectName("midiEnvelopeView");
    m_envelopeView->setDefaults(AudioSettings::MidiSynthesizerDefaults::AttackMsec,
                                AudioSettings::MidiSynthesizerDefaults::DecayMsec,
                                AudioSettings::MidiSynthesizerDefaults::DecayRatio,
                                AudioSettings::MidiSynthesizerDefaults::ReleaseMsec);
    bodyLayout->addWidget(m_envelopeView);

    const auto createParameterSlider = [](const int maximum, const int defaultValue) {
        const auto slider = new SVS::SeekBar;
        slider->setInterval(1);
        slider->setRange(0, maximum);
        slider->setDefaultValue(defaultValue);
        return slider;
    };
    const auto createParameterValueBox = [](const char *objectName, const int maximum) {
        const auto box = new SVS::ExpressionSpinBox;
        box->setObjectName(QString::fromLatin1(objectName));
        box->setRange(0, maximum);
        box->setFixedWidth(parameterValueWidth);
        // Prevent accidental value changes while scrolling the settings page.
        box->setWheelEventPolicy(WheelEventPolicy::Consume);
        box->setFocusPolicy(Qt::StrongFocus);
        return box;
    };

    using Defaults = AudioSettings::MidiSynthesizerDefaults;
    m_attackSpinBox = createParameterValueBox("midiAttack", EnvelopeCurveView::kMaxAttackMsec);
    m_attackSlider = createParameterSlider(EnvelopeCurveView::kMaxAttackMsec, Defaults::AttackMsec);
    m_decaySpinBox = createParameterValueBox("midiDecay", EnvelopeCurveView::kMaxDecayMsec);
    m_decaySlider = createParameterSlider(EnvelopeCurveView::kMaxDecayMsec, Defaults::DecayMsec);
    m_sustainSpinBox = createParameterValueBox("midiSustain", 100);
    m_sustainSlider = createParameterSlider(100, qRound(Defaults::DecayRatio * 100));
    m_releaseSpinBox = createParameterValueBox("midiRelease", EnvelopeCurveView::kMaxReleaseMsec);
    m_releaseSlider =
        createParameterSlider(EnvelopeCurveView::kMaxReleaseMsec, Defaults::ReleaseMsec);

    m_attackLabel = new QLabel(tr("Attack"));
    m_attackLabel->setObjectName("midiParamLabel");
    m_decayLabel = new QLabel(tr("Decay"));
    m_decayLabel->setObjectName("midiParamLabel");
    m_sustainLabel = new QLabel(tr("Sustain"));
    m_sustainLabel->setObjectName("midiParamLabel");
    m_releaseLabel = new QLabel(tr("Release"));
    m_releaseLabel->setObjectName("midiParamLabel");

    const auto paramsRow = new QWidget;
    const auto paramsLayout = new QHBoxLayout(paramsRow);
    paramsLayout->setContentsMargins({});
    paramsLayout->setSpacing(14);
    const auto addParameterColumn = [&](QLabel *label, QWidget *value, const QString &unit,
                                        SVS::SeekBar *slider) {
        const auto unitLabel = new QLabel(unit);
        unitLabel->setObjectName("midiParamUnit");
        const auto head = new QWidget;
        const auto headLayout = new QHBoxLayout(head);
        headLayout->setContentsMargins({});
        headLayout->setSpacing(6);
        headLayout->addWidget(label, 0, Qt::AlignVCenter);
        headLayout->addStretch();
        headLayout->addWidget(value, 0, Qt::AlignVCenter);
        headLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);

        const auto column = new QWidget;
        const auto columnLayout = new QVBoxLayout(column);
        columnLayout->setContentsMargins({});
        columnLayout->setSpacing(4);
        columnLayout->addWidget(head);
        columnLayout->addWidget(slider);
        paramsLayout->addWidget(column, 1);
    };
    addParameterColumn(m_attackLabel, m_attackSpinBox, QStringLiteral("ms"), m_attackSlider);
    addParameterColumn(m_decayLabel, m_decaySpinBox, QStringLiteral("ms"), m_decaySlider);
    addParameterColumn(m_sustainLabel, m_sustainSpinBox, QStringLiteral("%"), m_sustainSlider);
    addParameterColumn(m_releaseLabel, m_releaseSpinBox, QStringLiteral("ms"), m_releaseSlider);
    bodyLayout->addWidget(paramsRow);

    m_synthesizerCard->card()->setLayout(bodyLayout);
    mainLayout->addWidget(m_synthesizerCard);

    // Preview keyboard. The key bed has a fixed natural size, so the card only
    // scrolls when the window is too narrow for it. The bar is the plain widget
    // one: an overlay bar would be painted over the keys.
    m_previewKeyboard = new HorizontalPianoKeyboardView;
    m_previewKeyboard->setObjectName("midiPreviewKeyboard");
    m_keyboardScroll = new QScrollArea;
    m_keyboardScroll->setObjectName("midiPreviewKeyboardScroll");
    m_keyboardScroll->setFrameShape(QFrame::NoFrame);
    m_keyboardScroll->setWidgetResizable(false);
    m_keyboardScroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_keyboardScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_keyboardScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_keyboardScroll->setFocusPolicy(Qt::NoFocus);
    m_keyboardScroll->setWidget(m_previewKeyboard);

    // Reserve the bar's band only while it can actually scroll, so the card
    // stays tight at the default window size.
    const auto syncKeyboardScrollHeight = [this] {
        const auto *bar = m_keyboardScroll->horizontalScrollBar();
        const auto barHeight = bar->maximum() > bar->minimum() ? bar->sizeHint().height() : 0;
        m_keyboardScroll->setFixedHeight(m_previewKeyboard->height() + barHeight);
    };
    syncKeyboardScrollHeight();
    connect(m_keyboardScroll->horizontalScrollBar(), &QScrollBar::rangeChanged, this,
            [syncKeyboardScrollHeight](int, int) { syncKeyboardScrollHeight(); });

    m_keyboardCard = new OptionsCard;
    m_keyboardCard->setTitleVisible(false);
    const auto keyboardLayout = new QVBoxLayout;
    keyboardLayout->setContentsMargins(10, 10, 10, 10);
    keyboardLayout->setSpacing(0);
    keyboardLayout->addWidget(m_keyboardScroll);
    m_keyboardCard->card()->setLayout(keyboardLayout);
    mainLayout->addWidget(m_keyboardCard);

    // The envelope edits the same values as the value boxes, so each side
    // follows the other. A value set to what it already is does not signal, so
    // the two directions cannot loop.
    connect(m_attackSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), m_envelopeView,
            &EnvelopeCurveView::setAttack);
    connect(m_envelopeView, &EnvelopeCurveView::attackChanged, m_attackSpinBox,
            &QSpinBox::setValue);
    connect(m_decaySpinBox, QOverload<int>::of(&QSpinBox::valueChanged), m_envelopeView,
            &EnvelopeCurveView::setDecay);
    connect(m_envelopeView, &EnvelopeCurveView::decayChanged, m_decaySpinBox, &QSpinBox::setValue);
    connect(m_sustainSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](const int percent) { m_envelopeView->setSustain(percent / 100.0); });
    connect(m_envelopeView, &EnvelopeCurveView::sustainChanged, this,
            [this](const double ratio) { m_sustainSpinBox->setValue(qRound(ratio * 100)); });
    connect(m_releaseSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), m_envelopeView,
            &EnvelopeCurveView::setRelease);
    connect(m_envelopeView, &EnvelopeCurveView::releaseChanged, m_releaseSpinBox,
            &QSpinBox::setValue);

    connect(m_previewKeyboard, &HorizontalPianoKeyboardView::noteOn, this, [this](const int key) {
        m_synthHelper->noteOn(key);
        m_envelopeView->noteOn(key);
    });
    connect(m_previewKeyboard, &HorizontalPianoKeyboardView::noteOff, this, [this](const int key) {
        m_synthHelper->noteOff(key);
        m_envelopeView->noteOff(key);
    });

    // Mirror an attached MIDI keyboard. The device reports on its own thread, so
    // these connections are queued and land on the GUI thread.
    connect(m_noteMonitor, &MidiInputNoteMonitor::notePressed, this, [this](const int key) {
        m_previewKeyboard->setHeldKey(key, true);
        m_envelopeView->noteOn(key);
    });
    connect(m_noteMonitor, &MidiInputNoteMonitor::noteReleased, this, [this](const int key) {
        m_previewKeyboard->setHeldKey(key, false);
        m_envelopeView->noteOff(key);
    });
    connect(m_noteMonitor, &MidiInputNoteMonitor::allNotesReleased, this, [this] {
        m_previewKeyboard->clearHeldKeys();
        m_envelopeView->allNotesOff();
    });

    mainLayout->addStretch();
    widget->setLayout(mainLayout);
    widget->setContentsMargins({});

    auto ms = AudioSystem::midiSystem();

    connect(m_deviceComboBox, QOverload<int>::of(&ComboBox::currentIndexChanged), this,
            [this](const int index) {
                // The placeholder entry for a missing device carries no port id.
                if (m_deviceComboBox->itemData(index).isNull())
                    return;
                const auto deviceId = m_deviceComboBox->itemData(index).toString();
                if (!AudioSystem::midiSystem()->setDeviceId(deviceId)) {
                    WindowDialogs::critical(
                        this, {},
                        tr("Cannot open MIDI device %1").arg(m_deviceComboBox->itemText(index)));
                }
            });
    populateDevices();

    m_synthHelper->m_cachedGenerator = ms->generator();
    m_synthHelper->m_cachedAmplitude = ms->amplitudeDecibel();
    m_synthHelper->m_cachedAttackMsec = ms->attackMsec();
    m_synthHelper->m_cachedDecayMsec = ms->decayMsec();
    m_synthHelper->m_cachedDecayRatio = ms->decayRatio();
    m_synthHelper->m_cachedReleaseMsec = ms->releaseMsec();
    m_synthHelper->initialize(m_amplitudeSlider, m_amplitudeSpinBox, m_attackSlider,
                              m_attackSpinBox, m_decaySlider, m_decaySpinBox, m_sustainSlider,
                              m_sustainSpinBox, m_releaseSlider, m_releaseSpinBox);
    // A stored value can equal the initial one, which would not emit a change,
    // so seed the curve from the boxes instead of relying on the connections.
    m_envelopeView->setAttack(m_attackSpinBox->value());
    m_envelopeView->setDecay(m_decaySpinBox->value());
    m_envelopeView->setSustain(m_sustainSpinBox->value() / 100.0);
    m_envelopeView->setRelease(m_releaseSpinBox->value());
    selectGenerator(m_synthHelper->m_cachedGenerator);
    // The on-screen keyboard auditions the unsaved values through the preview
    // chain. The input synthesizer is separate, so mirror the same values on it
    // to keep an attached MIDI keyboard in step with the page.
    connect(m_synthHelper, &SettingPageSynthHelper::previewConfigChanged, this,
            &MidiPage::applyPreviewConfigToInput);

    if (const auto *theme = ThemeManager::instance())
        connect(theme, &ThemeManager::themeChanged, this, &MidiPage::refreshThemeIcons);

    retranslateUi();
    refreshThemeIcons();

    return widget;
}

MidiPage::MidiPage(QWidget *parent) : IOptionPage(parent) {
    // One monitor per page: createContentWidget() rebuilds the keyboard that
    // shows the held keys, while the monitor keeps watching the MIDI input.
    m_noteMonitor = new MidiInputNoteMonitor(this);
    const auto ms = AudioSystem::midiSystem();
    m_noteMonitor->attachTo(ms->integrator());
    // Ports appear and disappear while the page is open, and the device the
    // system keeps open can be lost at any time.
    connect(ms, &MidiSystem::devicesChanged, this, &MidiPage::populateDevices);
    connect(ms, &MidiSystem::deviceChanged, this, &MidiPage::populateDevices);
    initializePage();
}

void MidiPage::populateDevices() {
    if (!m_deviceComboBox)
        return;
    const auto ms = AudioSystem::midiSystem();
    const QSignalBlocker blocker(m_deviceComboBox);
    m_deviceComboBox->clear();

    const auto names = ms->ports().names();
    const auto ids = ms->ports().ids();
    QHash<QString, int> occurrences;
    for (int i = 0; i < names.size(); i++) {
        const auto &name = names.at(i);
        const auto occurrence = occurrences[name]++;
        // Ports of the same name need their occurrence to stay distinguishable.
        m_deviceComboBox->addItem(
            names.count(name) > 1 ? tr("%1 (Port %2)").arg(name).arg(occurrence + 1) : name,
            ids.at(i));
    }

    const auto deviceIndex = ms->isDeviceReady() ? m_deviceComboBox->findData(ms->deviceId()) : -1;
    if (deviceIndex < 0) {
        // Nothing works: name the device that is expected but unavailable.
        const auto missingName = MidiPortList::nameOf(ms->deviceId());
        m_deviceComboBox->addItem(missingName.isEmpty() ? tr("(Not working)")
                                                        : tr("%1 (Not working)").arg(missingName));
        m_deviceComboBox->setCurrentIndex(m_deviceComboBox->count() - 1);
    } else {
        m_deviceComboBox->setCurrentIndex(deviceIndex);
    }
    m_deviceComboBox->setToolTip(ms->deviceErrorString());
}

MidiPage::~MidiPage() {
    MidiPage::modifyOption();
}

void MidiPage::modifyOption() {
    const auto ms = AudioSystem::midiSystem();
    ms->setGenerator(m_synthHelper->m_cachedGenerator);
    ms->setAmplitudeDecibel(m_synthHelper->m_cachedAmplitude);
    ms->setAttackMsec(m_synthHelper->m_cachedAttackMsec);
    ms->setDecayMsec(m_synthHelper->m_cachedDecayMsec);
    ms->setDecayRatio(m_synthHelper->m_cachedDecayRatio);
    ms->setReleaseMsec(m_synthHelper->m_cachedReleaseMsec);
}

void MidiPage::selectGenerator(const int generator) {
    if (generator < 0 || generator >= m_waveTiles.size())
        return;
    m_waveTiles.at(generator)->setChecked(true);
}

void MidiPage::applyPreviewConfigToInput() {
    auto *midi = AudioSystem::midiSystem();
    if (!midi)
        return;
    midi->applySynthesizerConfig(
        m_synthHelper->m_cachedGenerator, m_synthHelper->m_cachedAmplitude,
        m_synthHelper->m_cachedAttackMsec, m_synthHelper->m_cachedDecayMsec,
        m_synthHelper->m_cachedDecayRatio, m_synthHelper->m_cachedReleaseMsec);
}

void MidiPage::resetSynthesizer() {
    using Defaults = AudioSettings::MidiSynthesizerDefaults;
    selectGenerator(Defaults::Generator);
    m_amplitudeSpinBox->setValue(Defaults::Amplitude);
    m_attackSpinBox->setValue(Defaults::AttackMsec);
    m_decaySpinBox->setValue(Defaults::DecayMsec);
    m_sustainSpinBox->setValue(qRound(Defaults::DecayRatio * 100));
    m_releaseSpinBox->setValue(Defaults::ReleaseMsec);
}

void MidiPage::refreshThemeIcons() {
    if (!m_resetButton || m_waveTiles.isEmpty())
        return;
    const auto colors = waveIconColors();
    if (colors.isValid()) {
        for (int index = 0; index < m_waveTiles.size(); ++index) {
            // The tiles are WaveformTileButton, a class local to this file, so the
            // header stores them as plain tool buttons.
            static_cast<WaveformTileButton *>(m_waveTiles.at(index))
                ->setWaveIcon(QString::fromLatin1(waveformTiles[index].iconPath), colors.off,
                              colors.on);
        }
    }
    m_resetButton->setActionIcon(QStringLiteral(":/svg/icons/arrow_undo_16_regular.svg"));
}

void MidiPage::changeEvent(QEvent *event) {
    QScrollArea::changeEvent(event);
    if (event->type() == QEvent::LanguageChange)
        retranslateUi();
}

void MidiPage::retranslateUi() {
    m_inputCard->setTitle(tr("MIDI Input"));
    m_deviceItem->setTitle(tr("&Device"));
    // The device labels carry translated parts, so rebuild them.
    populateDevices();

    m_synthesizerCard->setTitle(tr("Synthesizer"));
    m_amplitudeLabel->setText(tr("Amplitude"));
    m_attackLabel->setText(tr("Attack"));
    m_decayLabel->setText(tr("Decay"));
    m_sustainLabel->setText(tr("Sustain"));
    m_releaseLabel->setText(tr("Release"));
    m_resetButton->setToolTip(tr("Restore defaults"));

    const QString tileTexts[] = {tr("Sine wave"), tr("Square wave"), tr("Triangle Wave"),
                                 tr("Sawtooth wave")};
    for (int index = 0; index < m_waveTiles.size(); ++index)
        m_waveTiles.at(index)->setText(tileTexts[index]);
}
