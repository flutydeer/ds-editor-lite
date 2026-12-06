#pragma once

#include "UI/Dialogs/Base/QuickFormDialog.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <QPointer>

class SearchDialog final : public QuickFormDialog {
    Q_OBJECT
    Q_PROPERTY(QStringList matches READ matches NOTIFY resultsChanged)
    Q_PROPERTY(QString resultCountText READ resultCountText NOTIFY resultsChanged)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRowChanged)
public:
    explicit SearchDialog(SingingClip *clip, WindowDialogs::Owner parent = nullptr);
    [[nodiscard]] const QStringList &matches() const { return m_matches; }
    [[nodiscard]] QString resultCountText() const;
    [[nodiscard]] int currentRow() const { return m_currentRow; }
    Q_INVOKABLE void search(const QString &text, const QString &mode, bool caseSensitive, bool regex);
    Q_INVOKABLE void selectRow(int row);
    Q_INVOKABLE void step(int direction);

signals:
    void resultsChanged();
    void currentRowChanged();

protected:
    void placeInitialWindow() override;

private:
    QPointer<SingingClip> m_clip;
    QStringList m_matches;
    QList<int> m_noteIds;
    int m_currentRow = -1;
};
