#ifndef DS_EDITOR_LITE_SPEAKERMIXLIST_H
#define DS_EDITOR_LITE_SPEAKERMIXLIST_H

#include <QListWidget>
#include <QMap>
#include <QVector>
#include <QString>

#include <lite/ProjectModel/Voice/SpeakerInfo.h>

class QHBoxLayout;
class QLabel;
class ComboBox;
class DragHandle;
class SpeakerMixBar;

class SpeakerMixList : public QListWidget {
    Q_OBJECT

public:
    explicit SpeakerMixList(const QString &packageName, const QStringList &speakerTypes,
                            const QList<SpeakerInfo> &referenceSpeakers, SpeakerMixBar &bar,
                            QWidget *parent = nullptr);
    void setSpeakerTypes(const QStringList &speakerTypes);
    void setSpeakerDisplayNames(const QMap<QString, QString> &displayNames);
    void setSourceEditingEnabled(bool enabled);
    void setDoubleValues(const QVector<double> &values);
    QVector<int> getValues() const;
    QVector<QString> getLabels() const;

    void addSpeaker(const QString &speakerName);
    void removeSpeaker(const QString &speakerName);
    void setSpeakers(const QVector<QString> &speakerNames);

    SpeakerMixBar *getMixBar() const {
        return m_mixBar;
    }

signals:
    void speakerChanged(const QString &oldName, const QString &newName);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void startDrag(Qt::DropActions supportedActions) override;

private slots:
    void onItemOrderChanged();
    void onSpeakerTypeChanged(int index);
    void syncRowsFromBar(const QVector<double> &values);

private:
    struct RowComponents {
        QWidget *container;
        QHBoxLayout *layout;
        DragHandle *dragHandle;
        QWidget *colorDot;
        ComboBox *speakerComboBox;
        QLabel *positionLabel;
        QColor color;
        QString speakerName;
    };

    void createRow(const QString &speakerType = "default");
    QWidget *createRowWidget(const QString &speakerType);
    void setRowsValues(const QVector<double> &values);
    void redistributeValues();
    void syncRowsWithListItems();
    int findRowIndexBySender(const QObject *object) const;
    int findRowIndexBySpeaker(const QString &speakerName) const;
    void refreshComboBoxItems();
    void updateRowColor(RowComponents &row);
    void updateBarLabelsAndColors();
    QString speakerDisplayName(const QString &speakerName) const;
    QVector<QColor> getColors() const;
    int dropInsertionIndex(const QPoint &pos) const;
    bool isValidDropInsertionIndex(int insertionIndex) const;
    bool setDropInsertionIndex(int insertionIndex);
    void updateDropIndicator(int insertionIndex);
    void clearDropIndicator();

private:
    QString m_packageName;
    QStringList m_speakerTypes;
    QList<SpeakerInfo> m_referenceSpeakers;
    QMap<QString, QString> m_speakerDisplayNames;

    QVector<RowComponents> m_rows;
    SpeakerMixBar *m_mixBar;
    bool m_sourceEditingEnabled;
    QPoint m_dragStartPosition;
    int m_dragRow = -1;
    // True while the synchronous QDrag modal loop started from the handle is
    // running; replayed touch moves must not nest another startDrag().
    bool m_dragActive = false;
    QWidget *m_dropIndicator = nullptr;
};

#endif
