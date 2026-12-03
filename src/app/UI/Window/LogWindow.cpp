#include "LogWindow.h"
#include <lite/GUI/Utils/WindowDialogs.h>

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "UI/Utils/QuickIconProvider.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/WindowFrameUtils.h>
#include <lite/Support/LogBus.h>
#include <lite/Support/ObjectContext.h>

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QItemSelectionModel>
#include <QQuickItem>
#include <QScopedValueRollback>
#include <QStyle>
#include <QStyleOption>
#include <QTextLayout>
#include <QWidget>
#include <algorithm>

namespace {
    QVariantMap logColors() {
        const auto *theme = ThemeManager::instance();
        QVariantMap colors;
        for (const auto *token : {"surface.window",
                                  "surface.panel",
                                  "surface.input",
                                  "surface.sunken",
                                  "surface.popup",
                                  "control.fill.default",
                                  "control.fill.hover",
                                  "control.fill.pressed",
                                  "control.fill.disabled",
                                  "control.fill.checked",
                                  "control.fill.checkedHover",
                                  "control.fill.checkedPressed",
                                  "control.foreground.default",
                                  "control.foreground.pressed",
                                  "control.foreground.disabled",
                                  "control.border.default",
                                  "control.border.focus",
                                  "checkBox.fill.unchecked",
                                  "checkBox.fill.uncheckedHover",
                                  "checkBox.fill.uncheckedPressed",
                                  "accent.default",
                                  "text.primary",
                                  "text.secondary",
                                  "text.accent",
                                  "border.default",
                                  "border.strong",
                                  "selection.inactiveFill",
                                  "selection.text",
                                  "selection.textFill",
                                  "scrollbar.handle",
                                  "scrollbar.handleHover",
                                  "scrollbar.handlePressed"}) {
            const auto key = QString::fromLatin1(token);
            colors.insert(key, theme->semanticColor(key));
        }
        return colors;
    }
}

LogWindowModel::LogWindowModel(QObject *parent) : QAbstractTableModel(parent) {
}

int LogWindowModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_messages.size());
}

int LogWindowModel::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant LogWindowModel::data(const QModelIndex &index, const int role) const {
    if (!index.isValid() || index.row() >= m_messages.size())
        return {};

    const auto &message = m_messages.at(index.row());
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
            case TimeColumn:
                return message.time;
            case LevelColumn:
                return Log::LogMessage::levelText(message.level);
            case TagColumn:
                return message.tag;
            case TextColumn:
                return message.text;
            default:
                return {};
        }
    }
    if (role == Qt::ForegroundRole) {
        // Level colors resolve from the current theme at query time; an
        // invalid token keeps the view's default text color instead.
        const auto &theme = ThemeManager::instance();
        QColor color;
        switch (message.level) {
            case Log::Debug:
                color = theme->semanticColor(QStringLiteral("status.success"));
                break;
            case Log::Info:
                color = theme->semanticColor(QStringLiteral("status.info"));
                break;
            case Log::Warning:
                color = theme->semanticColor(QStringLiteral("status.warning"));
                break;
            case Log::Error:
            case Log::Fatal:
                color = theme->semanticColor(QStringLiteral("status.error"));
                break;
        }
        return color;
    }
    return {};
}

QHash<int, QByteArray> LogWindowModel::roleNames() const {
    auto roles = QAbstractTableModel::roleNames();
    roles.insert(Qt::ForegroundRole, QByteArrayLiteral("levelColor"));
    return roles;
}

void LogWindowModel::refreshAppearance() {
    if (!m_messages.isEmpty())
        emit dataChanged(index(0, 0), index(m_messages.size() - 1, ColumnCount - 1),
                         {Qt::ForegroundRole});
    emit headerDataChanged(Qt::Horizontal, 0, ColumnCount - 1);
}

QVariant LogWindowModel::headerData(const int section, const Qt::Orientation orientation,
                                    const int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
        case TimeColumn:
            return tr("Time");
        case LevelColumn:
            return tr("Level");
        case TagColumn:
            return tr("Tag");
        case TextColumn:
            return tr("Message");
        default:
            return {};
    }
}

void LogWindowModel::appendMessage(const Log::LogMessage &message) {
    const auto row = static_cast<int>(m_messages.size());
    beginInsertRows({}, row, row);
    m_messages.append(message);
    endInsertRows();

    if (m_messages.size() > maxRows) {
        beginRemoveRows({}, 0, 0);
        m_messages.removeFirst();
        endRemoveRows();
    }

    if (!message.tag.isEmpty() && !m_knownTags.contains(message.tag)) {
        m_knownTags.insert(message.tag);
        emit tagAdded(message.tag);
    }
}

void LogWindowModel::clear() {
    beginResetModel();
    m_messages.clear();
    endResetModel();
}

const Log::LogMessage &LogWindowModel::messageAt(const int row) const {
    return m_messages.at(row);
}

QStringList LogWindowModel::knownTags() const {
    auto tags = QStringList(m_knownTags.constBegin(), m_knownTags.constEnd());
    tags.sort(Qt::CaseInsensitive);
    return tags;
}

LogFilterProxyModel::LogFilterProxyModel(QObject *parent) : QSortFilterProxyModel(parent) {
}

void LogFilterProxyModel::setMinimumLevel(const Log::LogLevel level) {
    m_minimumLevel = level;
    invalidateRowsFilter();
}

void LogFilterProxyModel::setTagFilter(const QString &tag) {
    m_tagFilter = tag;
    invalidateRowsFilter();
}

void LogFilterProxyModel::setSearchText(const QString &text) {
    m_searchText = text;
    invalidateRowsFilter();
}

bool LogFilterProxyModel::filterAcceptsRow(const int sourceRow,
                                           const QModelIndex &sourceParent) const {
    Q_UNUSED(sourceParent)
    const auto model = static_cast<LogWindowModel *>(sourceModel());
    const auto &message = model->messageAt(sourceRow);

    if (message.level < m_minimumLevel)
        return false;
    if (!m_tagFilter.isEmpty() && message.tag != m_tagFilter)
        return false;
    if (!m_searchText.isEmpty() && !message.text.contains(m_searchText, Qt::CaseInsensitive) &&
        !message.tag.contains(m_searchText, Qt::CaseInsensitive))
        return false;
    return true;
}

LogWindow::LogWindow(QWidget *owner)
    : m_model(new LogWindowModel(this)), m_proxyModel(new LogFilterProxyModel(this)),
      m_selection(new QItemSelectionModel(m_proxyModel, this)), m_owner(owner) {
    ObjectContext::bind(this);
    setFlags(Qt::Window);
    if (owner) {
        setIcon(owner->windowIcon());
        owner->installEventFilter(this);
        updateOwner();
    }
    m_proxyModel->setSourceModel(m_model);
    QFont logFont;
    logFont.setFamilies({QStringLiteral("Cascadia Code"), QStringLiteral("Microsoft YaHei UI")});
    QStyleOption layout;
    layout.state |= QStyle::State_Window;
    const auto *style = qobject_cast<QApplication *>(QCoreApplication::instance())
                            ? QApplication::style()
                            : nullptr;
    const auto metric = [&](QStyle::PixelMetric id, int fallback) {
        return style ? style->pixelMetric(id, &layout) : fallback;
    };
    const auto headerMargin = metric(QStyle::PM_HeaderMargin, 4);
    const int rowHeight =
        qMax(22, QFontMetrics(QGuiApplication::font()).height() + 2 * headerMargin);
    QTextLayout lineMetrics(QStringLiteral("Hg"), logFont);
    lineMetrics.beginLayout();
    lineMetrics.createLine().setLineWidth(100);
    lineMetrics.endLayout();
    installEditorQuickIcons(*engine());
    setResizeMode(SizeRootObjectToView);
    setInitialProperties({
        {"messages", QVariant::fromValue(m_proxyModel)},
        {"selection", QVariant::fromValue(m_selection)},
        {"controlFont", QGuiApplication::font()},
        {"logFont", logFont},
        {"windowMargin", metric(QStyle::PM_LayoutLeftMargin, 11)},
        {"spacing", metric(QStyle::PM_LayoutHorizontalSpacing, 6)},
        {"rowExtent", rowHeight},
        {"rowTextTop", (rowHeight - lineMetrics.boundingRect().size().toSize().height()) / 2},
        {"colors", logColors()}
    });
    setSource(QUrl(QStringLiteral("qrc:/ui/LogViewer.qml")));
    auto *view = rootObject();
    if (!view)
        qFatal("The log viewer could not be loaded");
    connect(view, SIGNAL(levelRequested(int)), this, SLOT(selectLevel(int)));
    connect(view, SIGNAL(tagRequested(QString)), m_proxyModel, SLOT(setTagFilter(QString)));
    connect(view, SIGNAL(searchRequested(QString)), m_proxyModel, SLOT(setSearchText(QString)));
    connect(view, SIGNAL(rowPicked(int, int)), this, SLOT(selectRow(int, int)));
    connect(view, SIGNAL(allRowsRequested()), this, SLOT(selectAllRows()));
    connect(view, SIGNAL(clearRequested()), m_model, SLOT(clear()));
    connect(view, SIGNAL(copyRequested(bool)), this, SLOT(copySelection(bool)));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &LogWindow::updateTheme);
    resize(1280, 640);
    updateTheme();
    retranslateUi();

    for (const auto &message : LogBus::instance()->recentMessages())
        m_model->appendMessage(message);
    connect(LogBus::instance(), &LogBus::messageLogged, m_model, &LogWindowModel::appendMessage,
            Qt::QueuedConnection);
    connect(m_model, &LogWindowModel::tagAdded, this, &LogWindow::updateTags);
    updateTags();
}

void LogWindow::updateOwner() {
    if (auto *owner = WindowDialogs::presentationWindow(m_owner); owner && owner != transientParent())
        setTransientParent(owner);
}

bool LogWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_owner &&
        (event->type() == QEvent::Show || event->type() == QEvent::WinIdChange))
        updateOwner();
    return QQuickView::eventFilter(watched, event);
}

bool LogWindow::event(QEvent *event) {
    const auto type = event->type();
    const auto accepted = QQuickView::event(event);
    if (type == QEvent::LanguageChange && rootObject())
        retranslateUi();
    return accepted;
}

void LogWindow::showEvent(QShowEvent *event) {
    QQuickView::showEvent(event);
    WindowFrameUtils::applyFrameEffects(*this);
    QMetaObject::invokeMethod(rootObject(), "updateScrollPosition");
}

void LogWindow::closeEvent(QCloseEvent *event) {
    // Closing the window from the system frame changes the preference. Closing
    // it during project or application teardown preserves it for the next session.
    if (!m_closingFromApplication && event->spontaneous() && !QCoreApplication::closingDown()) {
        if (auto *runtime = AppContext::instance<Automation::CoreRuntime>()) {
            const auto snapshot = runtime->settings().getSettings();
            if (snapshot && snapshot.get().developer.showLogWindow) {
                auto settings = snapshot.get().developer;
                settings.showLogWindow = false;
                runtime->settings().updateDeveloper({}, settings);
            }
        }
    }
    QQuickView::closeEvent(event);
}

bool LogWindow::close() {
    // QWindow::close also delivers a spontaneous platform close event.
    const QScopedValueRollback guard(m_closingFromApplication, true);
    return QQuickView::close();
}

void LogWindow::updateTheme() {
    const auto colors = logColors();
    setColor(colors.value(QStringLiteral("surface.window")).value<QColor>());
    rootObject()->setProperty("colors", colors);
    m_model->refreshAppearance();
    if (isVisible())
        WindowFrameUtils::applyFrameEffects(*this);
}

void LogWindow::retranslateUi() {
    setTitle(tr("Log - %1").arg(QGuiApplication::applicationDisplayName()));
    const QStringList levels{tr("Debug"), tr("Info"), tr("Warning"), tr("Error"), tr("Fatal")};
    rootObject()->setProperty("levelNames", levels);
    rootObject()->setProperty("searchLabel", tr("Search message or tag"));
    rootObject()->setProperty("clearLabel", tr("Clear"));
    rootObject()->setProperty("autoScrollLabel", tr("Auto-scroll"));
    rootObject()->setProperty("copyLabel", tr("Copy"));
    rootObject()->setProperty("copyMessageLabel", tr("Copy Message Only"));
    m_model->refreshAppearance();
    updateTags();
}

void LogWindow::updateTags() {
    auto tags = m_model->knownTags();
    tags.prepend(tr("All tags"));
    rootObject()->setProperty("tagNames", tags);
}

void LogWindow::selectLevel(int index) {
    if (index >= Log::Debug && index <= Log::Fatal)
        m_proxyModel->setMinimumLevel(static_cast<Log::LogLevel>(index));
}

void LogWindow::selectRow(int row, int modifiers) {
    const auto index = m_proxyModel->index(row, 0);
    if (!index.isValid())
        return;
    const bool extend = modifiers & Qt::ShiftModifier;
    const bool add = modifiers & Qt::ControlModifier;
    if (!extend || !m_anchor.isValid())
        m_anchor = index;
    const auto from = extend ? qMin(m_anchor.row(), row) : row;
    const auto to = extend ? qMax(m_anchor.row(), row) : row;
    const QItemSelection rows(m_proxyModel->index(from, 0),
                              m_proxyModel->index(to, m_proxyModel->columnCount() - 1));
    m_selection->select(rows,
                        add ? (extend ? QItemSelectionModel::Select : QItemSelectionModel::Toggle)
                            : QItemSelectionModel::ClearAndSelect);
    m_selection->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
}

void LogWindow::selectAllRows() {
    const auto last =
        m_proxyModel->index(m_proxyModel->rowCount() - 1, m_proxyModel->columnCount() - 1);
    if (last.isValid())
        m_selection->select(QItemSelection(m_proxyModel->index(0, 0), last),
                            QItemSelectionModel::ClearAndSelect);
}

void LogWindow::copySelection(bool messageOnly) const {
    auto selected = m_selection->selectedRows();
    std::sort(selected.begin(), selected.end(),
              [](const auto &a, const auto &b) { return a.row() < b.row(); });
    QStringList lines;
    for (const auto &index : selected) {
        const auto source = m_proxyModel->mapToSource(index);
        if (source.isValid()) {
            const auto &message = m_model->messageAt(source.row());
            lines.append(messageOnly ? message.text : message.toPlainText());
        }
    }
    if (!lines.isEmpty())
        QGuiApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}
