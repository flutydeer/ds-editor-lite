#include "AppEnvironment.h"

#ifdef Q_OS_WIN
#  if QT_VERSION >= QT_VERSION_CHECK(6, 11, 1) && QT_VERSION <= QT_VERSION_CHECK(6, 11, 3)
#    include <QApplication>
#    include <QEvent>
#    include <QHash>
#    include <QLibraryInfo>
#    include <QMutex>
#    include <QQuickWidget>
#    include <QQuickWindow>
#    include <QtGui/private/qdxgivsyncservice_p.h>
#    include <rhi/qrhi_platform.h>

namespace {
    struct RetiredAdapters {
        QMutex mutex;
        QHash<quint64, qsizetype> references;
        bool cleanupScheduled = false;
    };

    RetiredAdapters &retiredAdapters() {
        static RetiredAdapters adapters;
        return adapters;
    }

    void releaseRetiredAdapters() {
        auto &adapters = retiredAdapters();
        QHash<quint64, qsizetype> references;
        {
            QMutexLocker guard(&adapters.mutex);
            references.swap(adapters.references);
            adapters.cleanupScheduled = false;
        }
        auto *service = QDxgiVSyncService::instance();
        for (auto it = references.cbegin(); it != references.cend(); ++it) {
            const LUID luid{DWORD(it.key()), LONG(it.key() >> 32)};
            for (qsizetype i = 0; i < it.value(); ++i)
                service->derefAdapter(luid);
        }
    }

    void observeDevice(QRhi *rhi) {
        if (!rhi)
            return;
        const auto adapterId = [](const auto *handles) {
            return (quint64(quint32(handles->adapterLuidHigh)) << 32) |
                   quint32(handles->adapterLuidLow);
        };
        quint64 id;
        if (rhi->backend() == QRhi::D3D11)
            id = adapterId(static_cast<const QRhiD3D11NativeHandles *>(rhi->nativeHandles()));
        else if (rhi->backend() == QRhi::D3D12)
            id = adapterId(static_cast<const QRhiD3D12NativeHandles *>(rhi->nativeHandles()));
        else
            return;
        if (!id)
            return;

        // QTBUG-148834: these Qt releases clear the LUID before releasing the
        // device's vblank reference. Retire real device IDs before Qt disposes of
        // its window list, after the application's rendering has finished.
        auto &adapters = retiredAdapters();
        {
            QMutexLocker guard(&adapters.mutex);
            if (!adapters.cleanupScheduled) {
                qAddPostRoutine(releaseRetiredAdapters);
                adapters.cleanupScheduled = true;
            }
        }
        // Multiple Quick windows can share one RHI. The key counts its disposal once.
        rhi->addCleanupCallback(&adapters, [id](QRhi *) {
            auto &adapters = retiredAdapters();
            QMutexLocker guard(&adapters.mutex);
            ++adapters.references[id];
        });
    }

    class GraphicsCleanup final : public QObject {
    public:
        using QObject::QObject;

        bool eventFilter(QObject *object, QEvent *event) override {
            if (event->type() != QEvent::PlatformSurface && event->type() != QEvent::Polish &&
                event->type() != QEvent::Show)
                return false;
            auto *scene = qobject_cast<QQuickWindow *>(object);
            if (!scene) {
                if (auto *widget = qobject_cast<QQuickWidget *>(object))
                    scene = widget->quickWindow();
            }
            if (scene && !scene->property("_liteDxgiCleanup").toBool()) {
                scene->setProperty("_liteDxgiCleanup", true);
                connect(
                    scene, &QQuickWindow::sceneGraphInitialized, scene,
                    [scene] { observeDevice(scene->rhi()); }, Qt::DirectConnection);
            }
            return false;
        }
    };
}
#  endif

void AppEnvironment::installWindowsGraphicsCleanup() {
#  if QT_VERSION >= QT_VERSION_CHECK(6, 11, 1) && QT_VERSION <= QT_VERSION_CHECK(6, 11, 3)
    const auto version = QLibraryInfo::version();
    if (version < QVersionNumber(6, 11, 1) || version > QVersionNumber(6, 11, 3) ||
        qApp->property("_liteDxgiCleanup").toBool())
        return;
    qApp->setProperty("_liteDxgiCleanup", true);
    qApp->installEventFilter(new GraphicsCleanup(qApp));
#  endif
}
#endif
