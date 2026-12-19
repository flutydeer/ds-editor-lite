#ifndef EXTRACTPITCHPARAMDIALOG_H
#define EXTRACTPITCHPARAMDIALOG_H

#include "UI/Dialogs/Base/OKCancelDialog.h"

class AudioClip;

class ExtractPitchParamDialog : public OKCancelDialog {
    Q_OBJECT

public:
    explicit ExtractPitchParamDialog(const QList<AudioClip *> &clips, WindowDialogs::Owner parent = nullptr);
    ~ExtractPitchParamDialog() override;
    int selectedClipId = -1;
    Q_INVOKABLE void selectSource(int row);

private:
    QList<int> m_clipIds;
};

#endif // EXTRACTPITCHPARAMDIALOG_H
