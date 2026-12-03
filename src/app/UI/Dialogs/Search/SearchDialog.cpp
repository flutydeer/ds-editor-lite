#include "SearchDialog.h"

#include "AppContext.h"
#include "Automation/CoreRuntime.h"
#include "Controller/ClipController.h"
#include "Controller/EditorViewController.h"
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <QApplication>
#include <QPainter>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWidget>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionButton>
#include <QVBoxLayout>

namespace {
    class RadioIndicators final : public QQuickImageProvider {
    public:
        RadioIndicators() : QQuickImageProvider(Pixmap) {}

        QPixmap requestPixmap(const QString &id, QSize *size, const QSize &) override {
            const auto parts = id.split('/');
            if (parts.size() != 6)
                return {};
            const auto side = parts[0].toInt();
            const qreal dpr = float(parts[1].toDouble());
            if (side <= 0 || dpr <= 0)
                return {};
            QStyleOptionButton option;
            option.rect = {0, 0, side, side};
            option.palette = QApplication::palette("QRadioButton");
            option.state = QStyle::State_Enabled | QStyle::State_Active;
            option.state |= parts[2] == "true" ? QStyle::State_On : QStyle::State_Off;
            option.state.setFlag(QStyle::State_MouseOver, parts[3] == "true");
            option.state.setFlag(QStyle::State_Sunken, parts[4] == "true");
            QPixmap image(option.rect.size() * dpr);
            image.setDevicePixelRatio(dpr);
            image.fill(Qt::transparent);
            {
                QPainter painter(&image);
                QApplication::style()->drawPrimitive(QStyle::PE_IndicatorRadioButton, &option, &painter);
            }
            if (size)
                *size = image.size();
            image.setDevicePixelRatio(1);
            return image;
        }
    };
}

SearchDialog::SearchDialog(SingingClip *clip, QWidget *parent) : Dialog(parent), m_clip(clip) {
    setProjectModal();
    if (clip)
        connect(clip, &QObject::destroyed, this, &QDialog::reject);
    setWindowTitle(tr("Search Lyrics"));
    resize(150, 300);
    auto *view = new QQuickWidget(body());
    view->engine()->addImageProvider(QStringLiteral("lyric-search-radio"), new RadioIndicators);
    view->setObjectName(QStringLiteral("lyricSearch"));
    view->setResizeMode(QQuickWidget::SizeRootObjectToView);
    view->setClearColor(Qt::transparent);
    view->setFocusPolicy(Qt::StrongFocus);
    setFocusProxy(view);
    auto *layout = new QVBoxLayout(body());
    layout->addWidget(view);
    view->setInitialProperties({{"controller", QVariant::fromValue(this)}, {"controlFont", font()},
                                {"rowSpacing", layout->spacing()},
                                {"radioSize", style()->pixelMetric(QStyle::PM_ExclusiveIndicatorWidth)}});
    view->setSource(QUrl(QStringLiteral("qrc:/ui/SearchLyrics.qml")));
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, &SearchDialog::colorsChanged);
    if (parent) {
        const auto bounds = QApplication::primaryScreen()->geometry();
        move(bounds.left() + bounds.width() * 3 / 4 - width() / 2,
             bounds.top() + bounds.height() / 4 - height() / 2);
    }
}

QVariantMap SearchDialog::colors() const {
    QVariantMap result;
    const auto *theme = ThemeManager::instance();
    for (const auto key : {"control.fill.default", "control.fill.hover", "control.fill.pressed",
                           "control.foreground.default", "control.foreground.disabled",
                           "control.border.default", "checkBox.fill.unchecked", "control.fill.checked",
                           "border.strong", "selection.inactiveFill", "selection.textFill",
                           "selection.text", "surface.input", "accent.default"})
        result.insert(QString::fromLatin1(key), theme->semanticColor(QString::fromLatin1(key)));
    return result;
}

QString SearchDialog::resultCountText() const {
    return tr("Found %L1 matches").arg(m_noteIds.size());
}

void SearchDialog::search(const QString &text, const QString &mode, bool caseSensitive, bool regex) {
    m_matches.clear();
    m_noteIds.clear();
    m_currentRow = -1;
    if (auto *runtime = AppContext::instance<Automation::CoreRuntime>(); runtime && m_clip) {
        const auto matches = runtime->notes().searchNotes(
            runtime->documentVersion().documentId, Automation::ClipId(m_clip->id()),
            text, mode, caseSensitive, regex);
        if (matches) {
            for (const auto &match : matches.get()) {
                m_matches.append(QStringLiteral("%1 (%2)").arg(
                    match.lyric, appModel->getBarBeatTickTime(m_clip->start() + match.localStart)));
                m_noteIds.append(match.noteId.value());
            }
        }
    }
    emit resultsChanged();
    if (m_noteIds.isEmpty())
        emit currentRowChanged();
    else
        selectRow(0);
}

void SearchDialog::selectRow(int row) {
    if (!m_clip || row < 0 || row >= m_noteIds.size())
        return;
    auto *note = m_clip->findNoteById(m_noteIds[row]);
    if (!note)
        return;
    m_currentRow = row;
    emit currentRowChanged();
    editorViewController->showBottomPanelPage(QStringLiteral("ClipEditor"));
    editorViewController->centerPianoRollAt(note->globalStart(), note->keyIndex());
    clipController->selectNotes({note->id()}, true);
}

void SearchDialog::step(int direction) {
    const int count = m_noteIds.size();
    if (count)
        selectRow((m_currentRow + (direction < 0 ? -1 : 1) + count) % count);
}
