#ifndef DS_EDITOR_LITE_SPEAKERMIXDIALOG_H
#define DS_EDITOR_LITE_SPEAKERMIXDIALOG_H

#include <lite/ProjectModel/AppModel/SpeakerMixData.h>
#include <lite/ProjectModel/Voice/SingerInfo.h>
#include "UI/Dialogs/Base/OKCancelDialog.h"

#include <QVariantMap>
#include <QWindow>

class QQuickWidget;
class SpeakerMixList;
using SpeakerMixModel::SpeakerMixData;

class SpeakerMixDialog : public OKCancelDialog {
    Q_OBJECT
    Q_PROPERTY(QVariantMap mixColors READ mixColors NOTIFY appearanceChanged)
    Q_PROPERTY(QStringList presetNames READ presetNames NOTIFY presetsChanged)
    Q_PROPERTY(int presetIndex READ presetIndex NOTIFY presetsChanged)

public:
    explicit SpeakerMixDialog(const SingerInfo &singerInfo, const SpeakerMixData &mixData,
                              WindowDialogs::Owner parent = nullptr);
    ~SpeakerMixDialog() override;
    void reject() override;
    SpeakerMixData speakerMixData() const;
    QVariantMap mixColors() const;

    QStringList presetNames() const {
        return m_presetNames;
    }

    int presetIndex() const {
        return m_presetIds.indexOf(m_currentPresetId);
    }

    Q_INVOKABLE QWindow *promptOwner() const;
    Q_INVOKABLE QVariantMap promptLayout() const;
    Q_INVOKABLE void selectPreset(int index);
    Q_INVOKABLE void savePreset(const QString &name);
    Q_INVOKABLE void deletePreset();
    Q_INVOKABLE void initializePreset();
    Q_INVOKABLE void toggleSource(const QString &id);
    Q_INVOKABLE void selectAllSources();
    Q_INVOKABLE void invertSources();

private slots:
    void onPromptVisibleChanged(bool visible);

signals:
    void appearanceChanged();
    void presetsChanged();
    void sourceDragCanceled();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applySpeakerMixDataToUi(const SpeakerMixData &mixData);
    void reloadPresets(const QString &selectedId = {});
    bool applyPresetToUi(const QString &presetId);
    SpeakerMixData buildCurrentSpeakerMixData() const;
    QVector<double> currentFullWeights() const;
    SpeakerInfo speakerById(const QString &id) const;

    SingerInfo m_singerInfo;
    SpeakerMixData m_result;
    SpeakerMixList *m_mixList = nullptr;
    QQuickWidget *m_view = nullptr;
    QStringList m_speakerIds;
    QStringList m_presetNames;
    QStringList m_presetIds;
    QString m_currentPresetId;
};

#endif
