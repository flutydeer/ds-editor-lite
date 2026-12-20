#pragma once

#include "OptionPageModel.h"

#include <QPointer>

class SettingsPathEditor : public QObject {
    Q_OBJECT
    Q_PROPERTY(OptionPageModel *page READ page WRITE setPage NOTIFY pageChanged REQUIRED)
    Q_PROPERTY(Setting::Key key MEMBER m_key NOTIFY keyChanged REQUIRED)
    Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged REQUIRED)
    Q_PROPERTY(QList<int> selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(int editing READ editing NOTIFY sessionChanged)
    Q_PROPERTY(int dragRow READ dragRow NOTIFY sessionChanged)
    Q_PROPERTY(int dropRow READ dropRow NOTIFY dropRowChanged)

public:
    using QObject::QObject;

    OptionPageModel *page() const {
        return m_page;
    }

    void setPage(OptionPageModel *page);

    const QStringList &paths() const {
        return m_paths;
    }

    void setPaths(const QStringList &paths);

    const QList<int> &selection() const {
        return m_selection;
    }

    int editing() const {
        return m_editing;
    }

    int dragRow() const {
        return m_dragRow;
    }

    int dropRow() const {
        return m_dropRow;
    }

    Q_INVOKABLE void select(int row, Qt::KeyboardModifiers modifiers);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void removeSelection();
    Q_INVOKABLE void moveBy(int step);
    Q_INVOKABLE void append(const QStringList &paths);
    Q_INVOKABLE void edit(int row);
    Q_INVOKABLE void finishEdit(const QString &value);
    Q_INVOKABLE void beginDrag(int row);
    Q_INVOKABLE void updateDrop(int row);
    Q_INVOKABLE void finishDrag();
    Q_INVOKABLE void cancel();

signals:
    void pageChanged();
    void keyChanged();
    void pathsChanged();
    void selectionChanged();
    void sessionChanged();
    void dropRowChanged();
    void committing();

private:
    void setSelection(QList<int> rows, int anchor);
    void save(const QStringList &paths, QList<int> selection = {});
    QPointer<OptionPageModel> m_page;
    Setting::Key m_key{};
    QStringList m_paths;
    QList<int> m_selection;
    int m_anchor = -1;
    int m_editing = -1;
    int m_dragRow = -1;
    int m_dropRow = -1;
};
