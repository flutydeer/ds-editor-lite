#ifndef LOGWINDOW_H
#define LOGWINDOW_H

#include <lite/Support/Log.h>

#include <QAbstractTableModel>
#include <QPointer>
#include <QQuickView>
#include <QSortFilterProxyModel>

class QItemSelectionModel;
class QWidget;

/// Table model holding all messages received from LogBus (bounded, oldest dropped)
class LogWindowModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column { TimeColumn, LevelColumn, TagColumn, TextColumn, ColumnCount };

    explicit LogWindowModel(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] int columnCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                      int role) const override;

    void appendMessage(const Log::LogMessage &message);
    [[nodiscard]] const Log::LogMessage &messageAt(int row) const;
    [[nodiscard]] QStringList knownTags() const;
    void refreshAppearance();

public slots:
    void clear();

signals:
    void tagAdded(const QString &tag);

private:
    static constexpr int maxRows = 10000;

    QList<Log::LogMessage> m_messages;
    QSet<QString> m_knownTags;
};

/// Proxy applying level / tag / text filters on top of LogWindowModel
class LogFilterProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT

public:
    explicit LogFilterProxyModel(QObject *parent = nullptr);

public slots:
    void setMinimumLevel(Log::LogLevel level);
    void setTagFilter(const QString &tag); // empty = all tags
    void setSearchText(const QString &text);

protected:
    [[nodiscard]] bool filterAcceptsRow(int sourceRow,
                                        const QModelIndex &sourceParent) const override;

private:
    Log::LogLevel m_minimumLevel = Log::Debug;
    QString m_tagFilter;
    QString m_searchText;
};

/// Standalone Logcat-style log viewer window. All messages arrive unfiltered
/// via LogBus; filtering happens in the proxy model, so changing the filter
/// re-applies to history instantly.
class LogWindow final : public QQuickView {
    Q_OBJECT

public:
    explicit LogWindow(QWidget *owner = nullptr);

public slots:
    bool close();

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void retranslateUi();
    void updateTheme();
    void updateOwner();
    void updateTags();

private slots:
    void selectLevel(int index);
    void selectRow(int row, int modifiers);
    void selectAllRows();
    void copySelection(bool messageOnly) const;

private:
    LogWindowModel *m_model;
    LogFilterProxyModel *m_proxyModel;
    QItemSelectionModel *m_selection;
    QPersistentModelIndex m_anchor;
    QPointer<QWidget> m_owner;
    bool m_closingFromApplication = false;
};

#endif // LOGWINDOW_H
