#ifndef DS_EDITOR_LITE_SPEAKERMIXDIALOG_H
#define DS_EDITOR_LITE_SPEAKERMIXDIALOG_H

#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include "UI/Dialogs/Base/OKCancelDialog.h"

#include <QPointer>
#include <functional>

class SpeakerMixList;
Q_MOC_INCLUDE("UI/Dialogs/SpeakerMix/SpeakerMixList.h")
using SpeakerMixModel::SpeakerMixData;

class SpeakerMixDialog : public OKCancelDialog {
    Q_OBJECT
    Q_PROPERTY(SpeakerMixList *sources READ sources CONSTANT)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)
    Q_PROPERTY(int presetIndex READ presetIndex NOTIFY presetsChanged)

public:
    explicit SpeakerMixDialog(const SingerInfo &singerInfo, const SpeakerMixData &mixData,
                              WindowDialogs::Owner parent = nullptr);
    ~SpeakerMixDialog() override;
    SpeakerMixData speakerMixData() const;
    SpeakerMixList *sources() const { return m_mixList; }

    QStringList presetNames() const {
        return m_presetNames;
    }

    int presetIndex() const {
        return m_presetIds.indexOf(m_currentPresetId);
    }

    Q_INVOKABLE void selectPreset(int index);
    Q_INVOKABLE void promptSavePreset();
    Q_INVOKABLE void promptDeletePreset();
    Q_INVOKABLE void promptInitializePreset();
    Q_INVOKABLE void toggleSource(const QString &id);
    Q_INVOKABLE void selectAllSources();
    Q_INVOKABLE void invertSources();

public slots:
    void accept() override;

signals:
    void promptFinished(bool naming);
    void presetsChanged();

protected:
    bool event(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void openPresetPrompt(const QString &message, bool naming,
                          std::function<void(const QString &)> confirmed);
    void updatePromptCommands(bool enabled);
    void savePreset(const QString &name);
    void deletePreset();
    void initializePreset();
    void applySpeakerMixDataToUi(const SpeakerMixData &mixData);
    void reloadPresets(const QString &selectedId = {});
    bool applyPresetToUi(const QString &presetId);
    SpeakerMixData buildCurrentSpeakerMixData() const;
    QVector<double> currentFullWeights() const;
    SpeakerInfo speakerById(const QString &id) const;

    SingerInfo m_singerInfo;
    SpeakerMixData m_result;
    SpeakerMixList *m_mixList = nullptr;
    QPointer<QQuickWindow> m_prompt;
    QStringList m_speakerIds;
    QStringList m_presetNames;
    QStringList m_presetIds;
    QString m_currentPresetId;
};

#endif
