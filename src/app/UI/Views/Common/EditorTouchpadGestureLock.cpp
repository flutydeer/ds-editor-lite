#include "EditorTouchpadGestureLock.h"

#include <cmath>

namespace EditorTouchpadGestureLock {

    void Lock::begin() {
        m_modality = Modality::None;
        m_last = Frame{};
        m_pendingScale = 1.0;
    }

    Step Lock::update(const Frame &frame) {
        Step step;
        step.inertia = frame.inertia;

        const double ratio =
            (m_last.scale > 0.0 && frame.scale > 0.0) ? frame.scale / m_last.scale : 1.0;
        const QPointF pan(frame.translationX - m_last.translationX,
                          frame.translationY - m_last.translationY);
        m_last = frame;

        m_pendingScale *= ratio;
        if (std::abs(m_pendingScale - 1.0) >= kScaleStep) {
            if (m_modality == Modality::Scroll)
                step.endScroll = true;
            if (m_modality != Modality::Zoom)
                step.beginZoom = true;
            m_modality = Modality::Zoom;
            step.zoom = m_pendingScale;
            m_pendingScale = 1.0;
            return step;
        }

        if (m_modality == Modality::Zoom)
            return step;

        if (m_modality == Modality::None) {
            if (std::hypot(pan.x(), pan.y()) < kPanSlop)
                return step;
            m_modality = Modality::Scroll;
            step.beginScroll = true;
            m_pendingScale = 1.0;
        }
        step.pan = pan;
        return step;
    }

    Step Lock::finish() {
        Step step;
        if (m_modality == Modality::Scroll)
            step.endScroll = true;
        if (m_modality == Modality::Zoom)
            step.endZoom = true;
        begin();
        return step;
    }

} // namespace EditorTouchpadGestureLock
