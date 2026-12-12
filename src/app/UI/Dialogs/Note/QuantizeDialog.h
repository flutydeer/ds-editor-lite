#ifndef QUANTIZEDIALOG_H
#define QUANTIZEDIALOG_H

#include "UI/Dialogs/Base/OKCancelDialog.h"

class QuantizeDialog : public OKCancelDialog {
    Q_OBJECT
    Q_PROPERTY(int gridIndex MEMBER m_gridIndex NOTIFY gridChanged)
    Q_PROPERTY(bool quantizeStart MEMBER m_quantizeStart NOTIFY optionsChanged)
    Q_PROPERTY(bool quantizeLength MEMBER m_quantizeLength NOTIFY optionsChanged)

public:
    explicit QuantizeDialog(WindowDialogs::Owner parent = nullptr);

    void setQuantize(int quantize);
    [[nodiscard]] int quantize() const;
    [[nodiscard]] bool quantizeStart() const { return m_quantizeStart; }
    [[nodiscard]] bool quantizeLength() const { return m_quantizeLength; }

signals:
    void gridChanged();
    void optionsChanged();

private:
    int m_gridIndex = 0;
    bool m_quantizeStart = true;
    bool m_quantizeLength = true;
};

#endif // QUANTIZEDIALOG_H
