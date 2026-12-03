#pragma once

#include "UI/Dialogs/Base/Dialog.h"
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <QVariantMap>

class QQuickWidget;

class SearchDialog final : public Dialog {
    Q_OBJECT
    Q_PROPERTY(QStringList matches READ matches NOTIFY resultsChanged)
    Q_PROPERTY(QString resultCountText READ resultCountText NOTIFY resultsChanged)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentRowChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY colorsChanged)
public:
    explicit SearchDialog(SingingClip *clip, QWidget *parent = nullptr);
    [[nodiscard]] const QStringList &matches() const { return m_matches; }
    [[nodiscard]] QString resultCountText() const;
    [[nodiscard]] int currentRow() const { return m_currentRow; }
    [[nodiscard]] QVariantMap colors() const;
    Q_INVOKABLE void search(const QString &text, const QString &mode, bool caseSensitive, bool regex);
    Q_INVOKABLE void selectRow(int row);
    Q_INVOKABLE void step(int direction);

signals:
    void resultsChanged();
    void currentRowChanged();
    void colorsChanged();

private:
    QPointer<SingingClip> m_clip;
    QStringList m_matches;
    QList<int> m_noteIds;
    int m_currentRow = -1;
};
