#include "PhonemeItem.h"

#include "Controller/ClipController.h"
#include "Controller/PlaybackController.h"
#include "Controller/Tasks/DecodeAudioTask.h"
#include "Global/TracksEditorGlobal.h"
#include "Modules/Audio/AudioContext.h"
#include "Modules/Inference/EditSessionManager.h"
#include "Modules/Inference/Utils/InferenceApplyGate.h"
#include "UI/Utils/AppColorPalette.h"
#include "UI/Views/Common/EditorRhiGeometry.h"
#include "UI/Views/TrackEditor/AudioWaveformSampler.h"

#include <lite/GUI/Controls/ToolTip.h>
#include <lite/GUI/Theme/ThemeManager.h>
#include <lite/GUI/Utils/TextPixmapCache.h>
#include <lite/ProjectModel/AppModel/AppModel.h>
#include <lite/ProjectModel/AppModel/Note.h>
#include <lite/ProjectModel/InferenceData/InferPiece.h>
#include <lite/ProjectModel/Utils/PhonemeHeadLayout.h>
#include <lite/Support/ObjectContext.h>
#include <TalcsFormat/FormatManager.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QQuickWindow>
#include <QSGRectangleNode>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
    qreal screenScale(const QQuickWindow *window) {
        const qreal dpr = window ? window->effectiveDevicePixelRatio() : 1;
        const int integral = qRound(dpr);
        // A scale override can leave rounding noise at a whole-number DPR. Qt's
        // rasterizer selects different dash and glyph coverage for a scaled pen.
        return qFuzzyCompare(float(dpr), float(integral)) ? integral : dpr;
    }

    void useScreenScale(QPainter &painter, qreal dpr) {
        const auto transform = painter.deviceTransform();
        if (!qFuzzyCompare(float(transform.m11()), float(dpr)) ||
            !qFuzzyCompare(float(transform.m22()), float(dpr)))
            painter.scale(dpr / transform.m11(), dpr / transform.m22());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    }

    QImage labelImage(const QString &text, const QFont &font, const QColor &color, qreal dpr) {
        auto *cache = TextPixmapCache::instance();
        const TextPixmapCache::Key key{text, font, color, dpr};
        if (!cache->contains(key)) {
            const auto size = QFontMetrics(font).size(Qt::TextSingleLine, text);
            QPixmap pixmap(size * dpr);
            pixmap.setDevicePixelRatio(dpr);
            pixmap.fill(Qt::transparent);
            {
                QPainter painter(&pixmap);
                painter.setFont(font);
                painter.setPen(color);
                painter.drawText(pixmap.rect(), text);
            }
            cache->insert(key, pixmap);
        }
        return cache->get(key).toImage();
    }
}

class PhonemeItem::Playhead final : public QQuickItem {
public:
    explicit Playhead(QQuickItem *parent) : QQuickItem(parent) {
        setFlag(ItemHasContents);
    }

    void place(qreal center, const QSizeF &viewport, qreal dpr, const QColor &color) {
        if (m_center == center && m_dpr == dpr && size() == viewport && m_color == color)
            return;
        m_center = center;
        m_dpr = dpr;
        m_color = color;
        setSize(viewport);
        update();
    }

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override {
        const auto viewport = window()->size();
        const auto pixels = viewport * m_dpr;
        if (pixels.isEmpty()) {
            delete oldNode;
            return nullptr;
        }
        auto *root = oldNode ? oldNode : new QSGNode;
        const qreal toLocalX = qreal(viewport.width()) / pixels.width();
        QVector<EditorRhiOverlayRect> columns;
        if (m_center >= -m_dpr && m_center <= width() * m_dpr + m_dpr)
            EditorRhiGeometry::appendAntialiasedVerticalOverlay(columns, m_center, 0, height(),
                                                                m_dpr, m_color);
        auto *next = root->firstChild();
        for (const auto &column : columns) {
            auto *node = static_cast<QSGRectangleNode *>(next);
            if (node) {
                next = node->nextSibling();
            } else {
                node = window()->createRectangleNode();
                root->appendChildNode(node);
            }
            auto color = column.color;
            color.setAlphaF(color.alphaF() * column.coverage);
            const auto rect = column.physicalViewportRect;
            node->setRect({rect.x() * toLocalX, 0, rect.width() * toLocalX, height()});
            node->setColor(color);
        }
        while (next) {
            auto *stale = next;
            next = next->nextSibling();
            delete stale;
        }
        return root;
    }

private:
    QColor m_color;
    qreal m_center = 0;
    qreal m_dpr = 1;
};

PhonemeItem::PhonemeItem(QQuickItem *parent)
    : QQuickPaintedItem(parent), m_document(SingletonRegistry::current()),
      m_font(QGuiApplication::font()), m_playhead(new Playhead(this)) {
    ObjectContext::bind(this);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    setClip(true);
    const auto watchWindow = [this](QQuickWindow *scene) {
        disconnect(m_windowVisibility);
        if (scene) {
            m_windowVisibility = connect(scene, &QWindow::visibleChanged, this, [this](bool shown) {
                if (!shown) {
                    cancelDrag();
                    clearHover();
                }
            });
        }
    };
    connect(this, &QQuickItem::windowChanged, this, watchWindow);
    watchWindow(window());
    refreshTheme();
    ObjectContext::connect(ThemeManager::instance(), &ThemeManager::themeChanged, this,
                           &PhonemeItem::refreshTheme);
    ObjectContext::connect(appModel, &AppModel::timelineChanged, this,
                           &PhonemeItem::onTimelineChanged);
    ObjectContext::connect(playbackController, &PlaybackController::visualPositionChanged, this,
                           &PhonemeItem::setPlaybackPosition);
    ObjectContext::connect(playbackController, &PlaybackController::lastPositionChanged, this,
                           &PhonemeItem::setLastPosition);
    m_lastPosition = playbackController->lastPosition();
    connect(this, &PhonemeItem::durationHintChanged, this, [this](int ms, const QPoint &position) {
        const auto text = QStringLiteral("%1 ms").arg(ms);
        const auto *screen = window() ? window()->screen() : nullptr;
        if (m_tooltip) {
            m_tooltip->setTitle(text);
            m_tooltip->moveAbovePointer(position, screen);
            return;
        }
        m_tooltip = new ToolTip(text, this);
        m_tooltip->setAnimationEnabled(false);
        m_tooltip->showAbovePointer(position, screen);
    });
    connect(this, &PhonemeItem::durationHintHidden, this, [this] {
        if (m_tooltip) {
            m_tooltip->hideImmediately();
            m_tooltip->deleteLater();
            m_tooltip = nullptr;
        }
    });
}

PhonemeItem::~PhonemeItem() {
    cancelDrag();
    disconnect(this, nullptr, this, nullptr);
    disconnect(m_windowVisibility);
    for (auto *task : std::as_const(m_loads))
        task->terminate();
}

void PhonemeItem::refreshTheme() {
    const auto *theme = ThemeManager::instance();
    setFillColor(theme->semanticColor(ThemeToken::EditorCanvas, QGuiApplication::palette().window().color()));
    m_hintTextColor = theme->semanticColor(ThemeToken::PhonemeHint, m_hintTextColor);
    m_textColor = theme->semanticColor(ThemeToken::PhonemeText, m_textColor);
    m_positionLineColor = theme->semanticColor(ThemeToken::PhonemePositionLine, m_positionLineColor);
    m_lastPositionLineColor = theme->semanticColor(ThemeToken::EditorLastPlayhead, m_lastPositionLineColor);
    m_noteBoundaryColor = theme->semanticColor(ThemeToken::PhonemeNoteBoundary, m_noteBoundaryColor);
    m_waveformColor = theme->semanticColor(ThemeToken::PhonemeWaveform, m_waveformColor);
    refreshContents();
}

void PhonemeItem::refreshContents() {
    polish();
    update();
    updatePlayhead();
}

QPointF PhonemeItem::devicePhase(qreal dpr) const {
    const QPointF point = m_viewportOrigin * dpr;
    return point - QPointF(point.toPoint());
}

void PhonemeItem::setViewportOrigin(const QPointF &origin) {
    if (origin == m_viewportOrigin)
        return;
    const qreal dpr = screenScale(window());
    const auto previous = devicePhase(dpr);
    m_viewportOrigin = origin;
    if (devicePhase(dpr) != previous)
        refreshContents();
}

void PhonemeItem::updatePlayhead() {
    const qreal dpr = screenScale(window());
    m_playhead->setVisible(canEdit());
    m_playhead->place(tickToX(m_position) * dpr + devicePhase(dpr).x(), size(), dpr,
                      m_positionLineColor);
}

void PhonemeItem::setTimeRange(double startTick, double endTick) {
    if (m_startTick == startTick && m_endTick == endTick)
        return;
    m_startTick = startTick;
    m_endTick = endTick;
    if (!canEdit()) {
        cancelDrag();
        clearHover();
    }
    refreshContents();
}

void PhonemeItem::setPlaybackPosition(double tick) {
    if (m_position != tick) {
        m_position = tick;
        updatePlayhead();
    }
}

void PhonemeItem::setLastPosition(double tick) {
    if (m_lastPosition != tick) {
        m_lastPosition = tick;
        update();
    }
}

void PhonemeItem::setTrackColorIndex(int index) {
    if (m_trackColorIndex != index) {
        m_trackColorIndex = index;
        refreshContents();
    }
}

void PhonemeItem::setLaneFont(const QFont &font) {
    if (m_font != font) {
        m_font = font;
        refreshContents();
    }
}

void PhonemeItem::setDataContext(SingingClip *clip) {
    const SingletonRegistry::Scope scope(m_document);
    if (m_clip && m_clip == clip)
        return;
    cancelDrag();
    if (m_clip)
        disconnect(m_clip, nullptr, this, nullptr);
    for (const auto &connection : std::as_const(m_pieceConnections))
        disconnect(connection);
    m_pieceConnections.clear();
    for (auto *task : std::as_const(m_loads))
        task->terminate();
    m_loads.clear();
    m_pieceWaveforms.clear();
    m_clip = clip;
    if (clip) {
        ObjectContext::connect(clip, &SingingClip::propertyChanged, this,
                               &PhonemeItem::onTimelineChanged);
        ObjectContext::connect(clip, &SingingClip::noteChanged, this,
                               &PhonemeItem::rebuildPhonemes);
        ObjectContext::connect(clip, &SingingClip::piecesChanged, this,
                               &PhonemeItem::onPiecesChanged);
        ObjectContext::connect(clip, &QObject::destroyed, this,
                               [this] { setDataContext(nullptr); });
        for (auto *piece : clip->pieces())
            watchPiece(piece);
    }
    rebuildPhonemes();
}

void PhonemeItem::onTimelineChanged() {
    if (!m_clip)
        return;
    for (auto it = m_pieceWaveforms.begin(); it != m_pieceWaveforms.end(); ++it) {
        it->sampler->invalidate();
        it->globalStartTick = it.key()->localStartTick(appModel->timeline()) + m_clip->start();
        it->globalEndTick = it.key()->localEndTick(appModel->timeline()) + m_clip->start();
    }
    rebuildPhonemes();
}

void PhonemeItem::updatePolish() {
    QQuickPaintedItem::updatePolish();
    const SingletonRegistry::Scope scope(m_document);
    m_dpr = screenScale(window());
    m_devicePhase = devicePhase(m_dpr);
    m_noteBoundaries.clear();
    m_phonemeBoundaries.clear();
    m_waveforms.clear();
    m_hint.clear();
    if (!canEdit()) {
        m_hint = QCoreApplication::translate("PhonemeView", "Zoom in to edit phonemes");
        return;
    }

    sampleWaveforms();
    const auto addBoundary = [this](int tick) {
        const auto x = tickToX(tick);
        m_noteBoundaries.emplaceBack(x, 0, x, height());
    };
    auto note =
        std::lower_bound(m_notes.cbegin(), m_notes.cend(), m_startTick,
                         [](const Note *n, double tick) { return n->globalStart() < tick; });
    for (; note != m_notes.cend() && (*note)->globalStart() <= m_endTick; ++note) {
        const auto start = (*note)->globalStart();
        if (!(*note)->isSlur())
            addBoundary(start);
        const auto next = std::next(note);
        if (next == m_notes.cend() || !(*next)->isSlur())
            addBoundary(start + (*note)->length());
    }

    const auto edited = AppColorPalette::instance()->phonemeEdited(m_trackColorIndex);
    auto phone = std::lower_bound(m_timedPhonemes.cbegin(), m_timedPhonemes.cend(), m_startTick,
                                  [](const auto *p, double tick) { return p->start < tick; });
    for (; phone != m_timedPhonemes.cend() && (*phone)->start <= m_endTick; ++phone) {
        const auto *p = *phone;
        const qreal x = tickToX(p->start + p->startOffset);
        const auto endTick =
            p->next ? p->next->start + p->next->startOffset : p->noteStart + p->noteLength;
        const auto image =
            labelImage(p->label, m_font, p->nameEdited ? edited : m_textColor, m_dpr);
        const qreal labelX =
            x + 2 + std::max(0.0, (tickToX(endTick) - x - 4 - image.width() / m_dpr) / 2);
        const qreal labelY = (height() - image.height() / m_dpr) / 2;
        m_phonemeBoundaries.append({
            x,
            p == m_hovered ? 2.5 : 1.5,
            p->offsetEdited ? edited : m_textColor,
            {labelX, labelY},
            image
        });
    }
}

void PhonemeItem::paintNoteLayer(QPainter *painter) const {
    painter->translate(m_devicePhase / m_dpr);
    for (const auto &waveform : m_waveforms)
        WaveformRenderUtils::renderWaveform(painter, m_waveformColor,
                                            WaveformRenderUtils::FilledMode, waveform);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(m_noteBoundaryColor, 1));
    painter->drawLines(m_noteBoundaries);
}

void PhonemeItem::paint(QPainter *painter) {
    useScreenScale(*painter, m_dpr);
    if (!m_hint.isEmpty()) {
        painter->translate(m_devicePhase / m_dpr);
        painter->setFont(m_font);
        painter->setPen(m_hintTextColor);
        painter->drawText(boundingRect(), m_hint, QTextOption(Qt::AlignCenter));
        return;
    }
    // Convert the note layer once instead of converting every short antialiased span.
    // Keep label images on the original surface to preserve their subpixel sampling.
    const auto *target = dynamic_cast<const QImage *>(painter->device());
    QImage layer;
    if (!m_noteBoundaries.isEmpty() && target &&
        target->format() == QImage::Format_RGBA8888_Premultiplied)
        layer = QImage((size() * m_dpr).toSize(), QImage::Format_ARGB32_Premultiplied);

    painter->save();
    if (layer.isNull()) {
        paintNoteLayer(painter);
    } else {
        layer.setDevicePixelRatio(m_dpr);
        layer.fill(fillColor());
        QPainter raster(&layer);
        useScreenScale(raster, m_dpr);
        paintNoteLayer(&raster);
        raster.end();
        painter->setCompositionMode(QPainter::CompositionMode_Source);
        painter->drawImage(QPointF(), layer);
    }
    painter->restore();

    painter->translate(m_devicePhase / m_dpr);
    for (const auto &boundary : std::as_const(m_phonemeBoundaries)) {
        painter->setPen(QPen(boundary.color, boundary.width));
        painter->drawLine(QLineF(boundary.x, 0, boundary.x, height()));
        if (!boundary.label.isNull())
            painter->drawImage(boundary.labelPosition, boundary.label);
    }
    painter->setPen(QPen(m_lastPositionLineColor, 1, Qt::DashLine));
    const qreal lastX = tickToX(m_lastPosition);
    painter->drawLine(QLineF(lastX, 0, lastX, height()));
}

void PhonemeItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        refreshContents();
}

void PhonemeItem::itemChange(ItemChange change, const ItemChangeData &data) {
    QQuickPaintedItem::itemChange(change, data);
    if (change == ItemSceneChange || change == ItemDevicePixelRatioHasChanged)
        refreshContents();
    if ((change == ItemVisibleHasChanged && !data.boolValue) ||
        (change == ItemEnabledHasChanged && !data.boolValue) ||
        (change == ItemSceneChange && !data.window)) {
        cancelDrag();
        clearHover();
    }
}

void PhonemeItem::wheelEvent(QWheelEvent *event) {
    const SingletonRegistry::Scope scope(m_document);
    if (event->modifiers() == Qt::ControlModifier)
        emit wheelHorScale(event);
    else if (event->modifiers() == Qt::ShiftModifier)
        emit wheelHorScroll(event);
    else
        event->ignore();
}

void PhonemeItem::mousePressEvent(QMouseEvent *event) {
    const SingletonRegistry::Scope scope(m_document);
    auto *phoneme = phonemeAtTick(xToTick(event->position().x()));
    if (event->button() != Qt::LeftButton || !phoneme || !m_clip ||
        editSessionManager->hasActiveTransaction()) {
        event->ignore();
        return;
    }
    QList<int> pieceIds;
    if (auto *note = m_clip->findNoteById(phoneme->noteId)) {
        for (auto *piece : m_clip->findPiecesByNotes({note}))
            pieceIds.append(piece->id());
    }
    m_sessionId = editSessionManager->beginTransaction(
        AppStatus::EditObjectType::Phoneme, m_clip->id(), {}, {phoneme->noteId}, pieceIds);
    appStatus->currentEditObject = AppStatus::EditObjectType::Phoneme;
    m_dragged = phoneme;
    m_mouseDownX = event->position().x();
    setHovered(phoneme);
    emit durationHintChanged(calculatePhonemeLengthInMs(*phoneme),
                             event->globalPosition().toPoint());
    event->accept();
}

void PhonemeItem::mouseMoveEvent(QMouseEvent *event) {
    if (!m_dragged)
        return;
    const SingletonRegistry::Scope scope(m_document);
    const auto *cur = m_dragged;
    const int requested =
        cur->start + qRound(xToTick(event->position().x()) - xToTick(m_mouseDownX));
    int left = cur->prior->start;
    if (cur->isFirstOfNote) {
        if (cur->isFirstOfPiece)
            left = cur->pieceHeadLeftBoundaryTick;
        else if (cur->prior->type != PhonemeViewModel::Sil)
            left = std::max(cur->prior->noteStart, left);
    }
    int right = cur->next ? cur->next->start : cur->noteStart + cur->noteLength;
    if (cur->isLastOfNote)
        right = std::min(right, cur->noteStart + cur->noteLength);
    // Keep an existing out-of-range boundary movable back towards the valid interval.
    const int start =
        std::clamp(requested, std::min(cur->start, left), std::max(cur->start, right));
    m_dragged->startOffset = start - cur->start;
    emit durationHintChanged(calculatePhonemeLengthInMs(*cur), event->globalPosition().toPoint());
    refreshContents();
}

void PhonemeItem::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton || !m_dragged) {
        event->ignore();
        return;
    }
    finishDrag(true);
    hoverAt(event->position());
    event->accept();
}

void PhonemeItem::mouseUngrabEvent() {
    cancelDrag();
}

void PhonemeItem::cancelDrag() {
    finishDrag(false);
}

void PhonemeItem::finishDrag(bool commit) {
    auto *phoneme = std::exchange(m_dragged, nullptr);
    if (!phoneme)
        return;
    const SingletonRegistry::Scope scope(m_document);
    const auto sessionId = std::exchange(m_sessionId, 0);
    auto *sessions = editSessionManager;
    const bool ownsSession = sessions && sessions->activeSession().sessionId == sessionId;
    const bool changed = commit && ownsSession && phoneme->startOffset != 0 && m_clip;
    if (changed)
        submitOffset(*phoneme);
    else
        phoneme->startOffset = 0;
    emit durationHintHidden();
    if (ownsSession) {
        sessions->endTransaction(sessionId, changed ? EditSessionEndReason::Commit
                                                    : EditSessionEndReason::Discard);
        if (!sessions->hasActiveTransaction() && appStatus)
            appStatus->currentEditObject = AppStatus::EditObjectType::None;
    }
    refreshContents();
}

void PhonemeItem::setHovered(PhonemeViewModel *phoneme) {
    if (m_hovered == phoneme)
        return;
    m_hovered = phoneme;
    setCursor(phoneme ? Qt::SizeHorCursor : Qt::ArrowCursor);
    refreshContents();
}

void PhonemeItem::hoverAt(const QPointF &position) {
    if (!m_dragged)
        setHovered(contains(position) ? phonemeAtTick(xToTick(position.x())) : nullptr);
}

void PhonemeItem::clearHover() {
    if (!m_dragged)
        setHovered(nullptr);
}

void PhonemeItem::hoverEnterEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PhonemeItem::hoverMoveEvent(QHoverEvent *event) {
    hoverAt(event->position());
}

void PhonemeItem::hoverLeaveEvent(QHoverEvent *) {
    clearHover();
}

double PhonemeItem::tickToX(double tick) const {
    return m_endTick > m_startTick ? width() * ((tick - m_startTick) / (m_endTick - m_startTick))
                                   : 0;
}

double PhonemeItem::xToTick(double x) const {
    return width() > 0 ? std::max(0.0, x / width() * (m_endTick - m_startTick) + m_startTick)
                       : m_startTick;
}

double PhonemeItem::ticksPerPixel() const {
    return width() > 0 ? (m_endTick - m_startTick) / width() : 0;
}

bool PhonemeItem::canEdit() const {
    const auto resolution = ticksPerPixel();
    return resolution > 0 && resolution < 6;
}

PhonemeItem::PhonemeViewModel *PhonemeItem::phonemeAtTick(double tick) const {
    if (!canEdit())
        return nullptr;
    const auto tolerance = ticksPerPixel() * AppGlobal::resizeTolerance;
    const auto it =
        std::upper_bound(m_timedPhonemes.cbegin(), m_timedPhonemes.cend(), tick - tolerance,
                         [](double t, const auto *phoneme) { return t < phoneme->start; });
    return it != m_timedPhonemes.cend() && (*it)->start < tick + tolerance ? *it : nullptr;
}

void PhonemeItem::rebuildPhonemes() {
    cancelDrag();
    clearHover();
    m_timedPhonemes.clear();
    m_phonemes.clear();
    m_notes = m_clip ? m_clip->notes().toList() : QList<Note *>();
    if (m_notes.isEmpty()) {
        refreshContents();
        return;
    }

    PhonemeViewModel *prior = nullptr;
    const auto append = [&](PhonemeViewModel::PhonemeType type) {
        auto &model = m_phonemes.emplace_back();
        model.type = type;
        model.prior = prior;
        if (prior)
            prior->next = &model;
        prior = &model;
        return &model;
    };
    auto *head = append(PhonemeViewModel::Sil);
    head->start = std::numeric_limits<int>::lowest();
    QHash<const Note *, const InferPiece *> pieceHeads;
    for (const auto *piece : m_clip->pieces()) {
        if (!piece->notes.isEmpty())
            pieceHeads.insert(piece->notes.first(), piece);
    }

    int lastNoteEnd = head->start;
    for (qsizetype i = 0; i < m_notes.size(); ++i) {
        const auto *note = m_notes.at(i);
        if (note->isSlur() || note->isSyllabification() || note->overlapped())
            continue;
        const auto start = note->globalStart();
        auto end = start + note->length();
        qsizetype wordEnd = i + 1;
        for (; wordEnd < m_notes.size(); ++wordEnd) {
            const auto *next = m_notes.at(wordEnd);
            if ((!next->isSlur() && !next->isSyllabification()) || next->overlapped() ||
                next->globalStart() > end)
                break;
            end = std::max(end, next->globalStart() + next->length());
        }
        if (start > lastNoteEnd && lastNoteEnd != head->start)
            append(PhonemeViewModel::Sil)->start = lastNoteEnd;

        const auto startMs = appModel->tickToMs(start);
        const auto names = note->phonemeNameSeq();
        const auto offsets = note->phonemeOffsetSeq();
        const auto *piece = pieceHeads.value(note);
        for (qsizetype k = 0; k < names.result().size(); ++k) {
            const auto &name = names.result().at(k);
            auto *phone = append(PhonemeViewModel::Normal);
            phone->noteId = note->id();
            phone->noteStart = start;
            phone->noteLength = end - start;
            phone->label = name.language == note->resolvedLanguage()
                               ? name.name
                               : name.language + QLatin1Char('/') + name.name;
            phone->nameEdited = names.isEdited();
            phone->offsetEdited = offsets.isEdited();
            phone->isFirstOfNote = k == 0;
            phone->isLastOfNote = k + 1 == names.result().size();
            if (piece && k == 0) {
                const auto layout = piece->phonemeHeadLayout();
                phone->isFirstOfPiece = true;
                phone->pieceHeadLeftBoundaryTick =
                    layout.earliestAllowedStartTick(appModel->timeline(), start);
                phone->pieceMinimumOffsetMs = layout.minimumAllowedOffsetMs();
            }
            if (k < offsets.result().size()) {
                phone->start = qRound(appModel->msToTick(startMs + offsets.result().at(k)));
                m_timedPhonemes.append(phone);
            }
        }
        lastNoteEnd = end;
        i = wordEnd - 1;
    }

    // An onset may precede its word. Keep document adjacency for editing, and
    // index the actual boundary times separately for visible range and hit tests.
    std::stable_sort(m_timedPhonemes.begin(), m_timedPhonemes.end(),
                     [](const auto *a, const auto *b) { return a->start < b->start; });
    refreshContents();
}

void PhonemeItem::submitOffset(PhonemeViewModel &phoneme) {
    const auto noteId = phoneme.noteId;
    const auto *first = &phoneme;
    while (!first->isFirstOfNote)
        first = first->prior;
    QList<int> offsets;
    const auto noteStartMs = appModel->tickToMs(phoneme.noteStart);
    for (const auto *p = first; p && p->noteId == noteId; p = p->next) {
        const auto startMs = appModel->tickToMs(p->start + p->startOffset);
        const int offset = qRound(startMs - noteStartMs);
        offsets.append(p->isFirstOfPiece ? std::max(offset, p->pieceMinimumOffsetMs) : offset);
    }
    phoneme.startOffset = 0;
    clipController->onAdjustPhonemeOffset(noteId, offsets);
}

int PhonemeItem::calculatePhonemeLengthInMs(const PhonemeViewModel &phoneme) const {
    const auto end = phoneme.next ? phoneme.next->start + phoneme.next->startOffset
                                  : phoneme.noteStart + phoneme.noteLength;
    return qRound(appModel->tickToMs(end) -
                  appModel->tickToMs(phoneme.start + phoneme.startOffset));
}

void PhonemeItem::watchPiece(InferPiece *piece) {
    if (!m_pieceConnections.contains(piece)) {
        m_pieceConnections.insert(piece,
                                  ObjectContext::connect(piece, &InferPiece::statusChanged, this,
                                                         [this, piece](InferStatus status) {
                                                             onPieceStatusChanged(piece, status);
                                                         }));
    }
    if (piece->acousticInferStatus == Success && !m_pieceWaveforms.contains(piece))
        loadWaveformAsync(piece);
}

void PhonemeItem::onPiecesChanged(const PieceList &, const PieceList &newPieces,
                                  const PieceList &discardedPieces) {
    for (auto *piece : discardedPieces) {
        disconnect(m_pieceConnections.take(piece));
        cancelWaveformLoad(piece->id());
        m_pieceWaveforms.remove(piece);
    }
    for (auto *piece : newPieces)
        watchPiece(piece);
    rebuildPhonemes();
}

void PhonemeItem::onPieceStatusChanged(InferPiece *piece, InferStatus status) {
    if (status == Success) {
        loadWaveformAsync(piece);
    } else {
        cancelWaveformLoad(piece->id());
        if (m_pieceWaveforms.remove(piece))
            refreshContents();
    }
}

void PhonemeItem::onWaveformReady(const int clipId, const int pieceId, const quint64 clipRevision,
                                  const QString &audioPath, const AudioInfoModel &info) {
    if (!m_clip)
        return;
    if (m_clip->id() != clipId)
        return;

    InferenceTaskContext context;
    context.taskType = "waveform";
    context.clipId = clipId;
    context.pieceId = pieceId;
    context.clipRevision = clipRevision;

    InferenceApplyGate::Options options;
    options.phase = "phoneme-view";
    options.requireNotesInPiece = false;
    options.checkSingerSpeaker = false;

    InferenceTaskResolution resolution;
    if (InferenceApplyGate::resolve(context, resolution, options) !=
        InferenceApplyGate::Decision::Apply) {
        return;
    }

    const auto piece = resolution.piece;
    if (piece->audioPath != audioPath)
        return;

    const int clipOffset = m_clip->start();
    PieceWaveform wf;
    wf.sampler = std::make_shared<AudioWaveformSampler>();
    wf.sampler->setPath(piece->audioPath);
    wf.audioInfo = info;
    wf.globalStartTick = piece->localStartTick(appModel->timeline()) + clipOffset;
    wf.globalEndTick = piece->localEndTick(appModel->timeline()) + clipOffset;

    m_pieceWaveforms[piece] = wf;
    refreshContents();
    emit waveformReady(pieceId);
}

void PhonemeItem::loadWaveformAsync(InferPiece *piece) {
    const int clipId = piece->clipId();
    const int pieceId = piece->id();
    const quint64 revision = piece->clip->inferenceRevision();
    const QString path = piece->audioPath;
    cancelWaveformLoad(pieceId);
    auto *audio = AudioContext::instance();
    if (path.isEmpty() || !audio || !audio->formatManager())
        return;

    // The document owns the format manager. The task owns its IO and can finish
    // on the worker after the clip, the view, or the whole document has closed.
    auto *task = new DecodeAudioTask;
    task->path = path;
    task->io = audio->formatManager()->getFormatLoad(path);
    m_loads.insert(pieceId, task);
    ObjectContext::connect(task, &Task::finished, this,
                           [this, task, clipId, pieceId, revision, path] {
                               if (m_loads.value(pieceId) != task)
                                   return;
                               m_loads.remove(pieceId);
                               if (task->success)
                                   onWaveformReady(clipId, pieceId, revision, path, task->result());
                           });
    connect(task, &Task::finished, task, &QObject::deleteLater);
    QThreadPool::globalInstance()->start(task);
}

void PhonemeItem::cancelWaveformLoad(int pieceId) {
    if (auto *task = m_loads.take(pieceId))
        task->terminate();
}

void PhonemeItem::sampleWaveforms() {
    if (m_pieceWaveforms.isEmpty())
        return;
    const auto viewTicksPerPixel = ticksPerPixel();
    if (viewTicksPerPixel <= 0.0)
        return;
    const auto horizontalScale = AppGlobal::ticksPerQuarterNote /
                                 (viewTicksPerPixel * TracksEditorGlobal::pixelsPerQuarterNote);
    const auto leftMarginPx = tickToX(0.0);
    const auto &timeline = appModel->timeline();

    for (auto it = m_pieceWaveforms.constBegin(); it != m_pieceWaveforms.constEnd(); ++it) {
        const auto &wf = it.value();
        if (!wf.sampler)
            continue;

        if (wf.globalEndTick <= m_startTick || wf.globalStartTick >= m_endTick)
            continue;

        const double x1 = tickToX(wf.globalStartTick);
        const double x2 = tickToX(wf.globalEndTick);
        const QRectF wfRect(x1, 0, x2 - x1, height());
        m_waveforms.append(wf.sampler->sample({
            .audioInfo = &wf.audioInfo,
            .timeline = &timeline,
            .materialStartTick = wf.globalStartTick,
            .visibleStartTick = qRound(std::max<double>(m_startTick, wf.globalStartTick)),
            .previewSceneRect = wfRect,
            .visibleSceneRect = boundingRect(),
            .horizontalScale = horizontalScale,
            .pixelsPerQuarterNote = TracksEditorGlobal::pixelsPerQuarterNote,
            .leftMarginPx = leftMarginPx,
            .devicePixelRatio = m_dpr,
            .amplitudeScale = AudioWaveformSampler::AmplitudeScale::Logarithmic,
        }));
    }
}

QColor PhonemeItem::hintTextColor() const {
    return m_hintTextColor;
}

void PhonemeItem::setHintTextColor(const QColor &color) {
    if (m_hintTextColor == color)
        return;
    m_hintTextColor = color;
    refreshContents();
}

QColor PhonemeItem::textColor() const {
    return m_textColor;
}

void PhonemeItem::setTextColor(const QColor &color) {
    if (m_textColor == color)
        return;
    m_textColor = color;
    refreshContents();
}

QColor PhonemeItem::positionLineColor() const {
    return m_positionLineColor;
}

void PhonemeItem::setPositionLineColor(const QColor &color) {
    if (m_positionLineColor == color)
        return;
    m_positionLineColor = color;
    updatePlayhead();
}

QColor PhonemeItem::lastPositionLineColor() const {
    return m_lastPositionLineColor;
}

void PhonemeItem::setLastPositionLineColor(const QColor &color) {
    if (m_lastPositionLineColor == color)
        return;
    m_lastPositionLineColor = color;
    update();
}

QColor PhonemeItem::noteBoundaryColor() const {
    return m_noteBoundaryColor;
}

void PhonemeItem::setNoteBoundaryColor(const QColor &color) {
    if (m_noteBoundaryColor == color)
        return;
    m_noteBoundaryColor = color;
    refreshContents();
}

QColor PhonemeItem::waveformColor() const {
    return m_waveformColor;
}

void PhonemeItem::setWaveformColor(const QColor &color) {
    if (m_waveformColor == color)
        return;
    m_waveformColor = color;
    refreshContents();
}
