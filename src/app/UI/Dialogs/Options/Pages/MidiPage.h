#ifndef MIDIPAGE_H
#define MIDIPAGE_H

#include "IOptionPage.h"

#include <QList>

class ComboBox;
class EnvelopeCurveView;
class HorizontalPianoKeyboardView;
class MidiInputNoteMonitor;
class OptionListCard;
class OptionsCard;
class OptionsCardItem;
class QLabel;
class QToolButton;
class SettingPageSynthHelper;
class ToolButton;

namespace SVS {
    class SeekBar;
    class ExpressionDoubleSpinBox;
    class ExpressionSpinBox;
}

class MidiPage : public IOptionPage {
    Q_OBJECT
public:
    explicit MidiPage(QWidget *parent = nullptr);
    ~MidiPage() override;

protected:
    void modifyOption() override;
    QWidget *createContentWidget() override;
    void changeEvent(QEvent *event) override;

private:
    void retranslateUi();
    void populateDevices();
    void selectGenerator(int generator);
    void resetSynthesizer();
    void refreshThemeIcons();
    /// Mirrors the unsaved control values on the input synthesizer, so a MIDI
    /// keyboard attached to the app sounds like the values this page shows.
    void applyPreviewConfigToInput();

    SettingPageSynthHelper *m_synthHelper = nullptr;
    MidiInputNoteMonitor *m_noteMonitor = nullptr;
    ComboBox *m_deviceComboBox = nullptr;
    SVS::SeekBar *m_amplitudeSlider = nullptr;
    SVS::ExpressionDoubleSpinBox *m_amplitudeSpinBox = nullptr;
    SVS::SeekBar *m_attackSlider = nullptr;
    SVS::ExpressionSpinBox *m_attackSpinBox = nullptr;
    SVS::SeekBar *m_decaySlider = nullptr;
    SVS::ExpressionSpinBox *m_decaySpinBox = nullptr;
    SVS::SeekBar *m_sustainSlider = nullptr;
    SVS::ExpressionSpinBox *m_sustainSpinBox = nullptr;
    SVS::SeekBar *m_releaseSlider = nullptr;
    SVS::ExpressionSpinBox *m_releaseSpinBox = nullptr;
    QLabel *m_amplitudeLabel = nullptr;
    QLabel *m_attackLabel = nullptr;
    QLabel *m_decayLabel = nullptr;
    QLabel *m_sustainLabel = nullptr;
    QLabel *m_releaseLabel = nullptr;
    QList<QToolButton *> m_waveTiles;
    EnvelopeCurveView *m_envelopeView = nullptr;
    ToolButton *m_resetButton = nullptr;
    OptionListCard *m_inputCard = nullptr;
    OptionsCard *m_synthesizerCard = nullptr;
    OptionsCard *m_keyboardCard = nullptr;
    QScrollArea *m_keyboardScroll = nullptr;
    HorizontalPianoKeyboardView *m_previewKeyboard = nullptr;
    OptionsCardItem *m_deviceItem = nullptr;
};

#endif // MIDIPAGE_H
