#ifndef PHONEMEITEM_H
#define PHONEMEITEM_H

#include "UI/Utils/WaveformRenderUtils.h"

#include <lite/Core/SingletonRegistry.h>
#include <lite/ProjectModel/AppModel/AudioInfoModel.h>
#include <lite/ProjectModel/AppModel/SingingClip.h>
#include <lite/ProjectModel/InferenceData/InferStatus.h>

#include <QFont>
#include <QImage>
#include <QLineF>
#include <QMap>
#include <QPointer>
#include <QQuickPaintedItem>

#include <deque>
#include <memory>

class AudioWaveformSampler;
class DecodeAudioTask;
class InferPiece;
class ToolTip;

class PhonemeItem final : public QQuickPaintedItem {
    Q_OBJECT

public:
    explicit PhonemeItem(QQuickItem *parent = nullptr);
    ~PhonemeItem() override;

    void setDataContext(SingingClip *clip);
    void setTimeRange(double startTick, double endTick);
    void setPlaybackPosition(double tick);
    void setLastPosition(double tick);
    void setTrackColorIndex(int index);
    void setLaneFont(const QFont &font);
    void setViewportOrigin(const QPointF &origin);
    void hoverAt(const QPointF &position);
    void clearHover();
    void cancelDrag();

    QColor hintTextColor() const;
    void setHintTextColor(const QColor &color);
    QColor textColor() const;
    void setTextColor(const QColor &color);
    QColor positionLineColor() const;
    void setPositionLineColor(const QColor &color);
    QColor lastPositionLineColor() const;
    void setLastPositionLineColor(const QColor &color);
    QColor noteBoundaryColor() const;
    void setNoteBoundaryColor(const QColor &color);
    QColor waveformColor() const;
    void setWaveformColor(const QColor &color);

signals:
    void wheelHorScale(QWheelEvent *event);
    void wheelHorScroll(QWheelEvent *event);
    void waveformReady(int pieceId);
    void durationHintChanged(int durationMs, const QPoint &globalPosition);
    void durationHintHidden();

protected:
    void paint(QPainter *painter) override;
    void updatePolish() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;

private:
    struct PhonemeViewModel {
        enum PhonemeType { Normal, Sil };

        PhonemeType type = Normal;
        int noteId = -1;
        int noteStart = 0;
        int noteLength = 0;
        QString label;
        int start = 0;
        bool nameEdited = false;
        bool offsetEdited = false;
        bool isFirstOfNote = false;
        bool isLastOfNote = false;
        bool isFirstOfPiece = false;
        int pieceHeadLeftBoundaryTick = 0;
        int pieceMinimumOffsetMs = 0;
        int startOffset = 0;
        PhonemeViewModel *prior = nullptr;
        PhonemeViewModel *next = nullptr;
    };

    struct PieceWaveform {
        std::shared_ptr<AudioWaveformSampler> sampler;
        AudioInfoModel audioInfo;
        int globalStartTick = 0;
        int globalEndTick = 0;
    };

    struct Boundary {
        qreal x;
        qreal width;
        QColor color;
        QPointF labelPosition;
        QImage label;
    };
    class Playhead;

    void refreshContents();
    void refreshTheme();
    void paintNoteLayer(QPainter *painter) const;
    void updatePlayhead();
    QPointF devicePhase(qreal dpr) const;
    void rebuildPhonemes();
    void onTimelineChanged();
    void onPiecesChanged(const PieceList &pieces, const PieceList &newPieces,
                         const PieceList &discardedPieces);
    void watchPiece(InferPiece *piece);
    void onPieceStatusChanged(InferPiece *piece, InferStatus status);
    void loadWaveformAsync(InferPiece *piece);
    void cancelWaveformLoad(int pieceId);
    void onWaveformReady(int clipId, int pieceId, quint64 clipRevision, const QString &audioPath,
                         const AudioInfoModel &info);
    void sampleWaveforms();
    double tickToX(double tick) const;
    double xToTick(double x) const;
    double ticksPerPixel() const;
    bool canEdit() const;
    PhonemeViewModel *phonemeAtTick(double tick) const;
    void setHovered(PhonemeViewModel *phoneme);
    void finishDrag(bool commit);
    void submitOffset(PhonemeViewModel &phoneme);
    int calculatePhonemeLengthInMs(const PhonemeViewModel &phoneme) const;

    const SingletonRegistry::Context m_document;
    QPointer<SingingClip> m_clip;
    QList<Note *> m_notes;
    // Neighbor addresses stay valid as the ordered word and silence spans are appended.
    std::deque<PhonemeViewModel> m_phonemes;
    QList<PhonemeViewModel *> m_timedPhonemes;
    QMap<InferPiece *, PieceWaveform> m_pieceWaveforms;
    QHash<InferPiece *, QMetaObject::Connection> m_pieceConnections;
    QHash<int, DecodeAudioTask *> m_loads;
    PhonemeViewModel *m_hovered = nullptr;
    PhonemeViewModel *m_dragged = nullptr;
    qreal m_mouseDownX = 0;
    quint64 m_sessionId = 0;
    double m_startTick = 0;
    double m_endTick = 0;
    double m_position = 0;
    double m_lastPosition = 0;
    int m_trackColorIndex = 0;
    QFont m_font;
    QColor m_hintTextColor{255, 255, 255, 80};
    QColor m_textColor{180, 180, 180};
    QColor m_positionLineColor{200, 200, 200};
    QColor m_lastPositionLineColor{160, 160, 160};
    QColor m_noteBoundaryColor{49, 53, 63};
    QColor m_waveformColor{49, 53, 63};
    Playhead *m_playhead;
    ToolTip *m_tooltip = nullptr;
    QPointF m_viewportOrigin;
    QMetaObject::Connection m_windowVisibility;

    // Polish resolves project services and samples audio on the GUI thread.
    // Paint reads these values while Quick synchronizes the scene graph.
    qreal m_dpr = 1;
    QPointF m_devicePhase;
    QString m_hint;
    QList<QLineF> m_noteBoundaries;
    QList<Boundary> m_phonemeBoundaries;
    QList<WaveformRenderUtils::SampledWaveform> m_waveforms;
};

#endif // PHONEMEITEM_H
