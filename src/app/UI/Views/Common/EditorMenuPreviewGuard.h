#ifndef EDITORMENUPREVIEWGUARD_H
#define EDITORMENUPREVIEWGUARD_H

#include "UI/Utils/QuickMenu.h"
#include <QAction>
#include <QObject>

#include <functional>
#include <utility>

class EditorMenuPreviewGuard final : public QObject {
public:
    EditorMenuPreviewGuard(QuickMenu *menu, QAction *previewAction,
                           std::function<void()> clearCallback)
        : QObject(menu), m_previewAction(previewAction), m_clearPreview(std::move(clearCallback)) {
        Q_ASSERT(menu);
        connect(menu, &QuickMenu::hovered, this, [this](QAction *action) {
            if (action != m_previewAction)
                this->clearPreview();
        });
        connect(menu, &QuickMenu::aboutToHide, this, [this] { this->clearPreview(); });
    }

private:
    void clearPreview() const {
        if (m_clearPreview)
            m_clearPreview();
    }

    QAction *m_previewAction = nullptr;
    std::function<void()> m_clearPreview;
};

#endif // EDITORMENUPREVIEWGUARD_H
