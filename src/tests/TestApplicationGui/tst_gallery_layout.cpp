#include "tst_application_gui.h"
#include "UiGallery.h"
#include "../TestSupport/RenderedColors.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <algorithm>
#include <stdexcept>

using UiGallery::Gallery;
using UiGallery::Module;

void ApplicationGuiTests::uiGalleryLayoutGroupsModules() try {
    QTemporaryDir output;
    QVERIFY(output.isValid());

    struct Sample {
        Module module;
        QString title;
        QSize size;
        QColor color;
    };

    // Interleave modules to exercise grouping and use different aspect ratios within a row.
    const QList<Sample> samples{
        {Module::Workspace, QStringLiteral("Wide sample"),    {1500, 700}, Qt::red    },
        {Module::Tracks,    QStringLiteral("Another module"), {700, 400},  Qt::blue   },
        {Module::Workspace, QStringLiteral("Tall sample"),    {600, 1000}, Qt::green  },
        {Module::Workspace, QStringLiteral("Small sample"),   {180, 90},   Qt::white  },
        {Module::Workspace, QStringLiteral("Wrap sample A"),  {1500, 700}, Qt::cyan   },
        {Module::Workspace, QStringLiteral("Wrap sample B"),  {1500, 700}, Qt::magenta},
        {Module::Workspace, QStringLiteral("Wrap sample C"),  {1500, 700}, Qt::yellow },
    };
    Gallery gallery(output.path());
    for (const auto &sample : samples) {
        const auto path = sample.title + QStringLiteral(".png");
        QImage image(sample.size, QImage::Format_RGB32);
        image.fill(sample.color);
        QVERIFY(image.save(output.filePath(path)));
        gallery.addReference(sample.module, sample.title, path);
    }
    gallery.writeSheet();
    QFile file(output.filePath("ui-review.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto report = QJsonDocument::fromJson(file.readAll()).object();
    QVERIFY(report.value("complete").toBool());
    const auto theme = qEnvironmentVariable("LITE_CAPTURE_THEME", "light");
    QCOMPARE(report.value("theme").toString(), theme);
    const int sheetWidth = report.value("size").toArray()[0].toInt();
    const int sheetHeight = report.value("size").toArray()[1].toInt();
    QVERIFY(sheetWidth <= 5120);
    const QImage sheet(output.filePath("ui-review.png"));
    QCOMPARE(sheet.size(), QSize(sheetWidth, sheetHeight));
    const auto rect = [](const QJsonValue &value) {
        const auto a = value.toArray();
        return QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
    };
    QList<QString> remaining;
    for (const auto &sample : samples)
        remaining.append(sample.title);
    int previousBottom = -1;
    QRect content;
    QSet<Module> grouped;
    QSet<QString> ids;
    QSet<QString> titles;
    bool wrapped = false;
    for (const auto &sectionValue : report.value("sections").toArray()) {
        const auto section = sectionValue.toObject();
        const auto heading = rect(section.value("headingRect"));
        QVERIFY(heading.top() > previousBottom);
        const auto images = section.value("images").toArray();
        QVERIFY(!images.isEmpty());
        const auto id = section.value("id").toString();
        const auto headingText = section.value("title").toString();
        QVERIFY(!id.isEmpty() && !ids.contains(id));
        QVERIFY(!headingText.isEmpty() && !titles.contains(headingText));
        ids.insert(id);
        titles.insert(headingText);
        std::optional<Module> group;
        QHash<int, int> rowCenters;
        QList<QRect> occupied;
        for (const auto &imageValue : images) {
            const auto image = imageValue.toObject();
            const auto title = image.value("caption").toString();
            const auto sample = std::find_if(samples.begin(), samples.end(),
                                             [&](const Sample &s) { return s.title == title; });
            QVERIFY(sample != samples.end());
            QVERIFY(remaining.removeOne(title));
            if (!group) {
                group = sample->module;
                QVERIFY(!grouped.contains(*group));
                grouped.insert(*group);
            }
            QVERIFY(*group == sample->module);
            const auto path = image.value("file").toString();
            QVERIFY(path.startsWith(QStringLiteral("modules/%1/").arg(id)));
            QCOMPARE(QImage(output.filePath(path)).size(), sample->size);
            const auto pixels = rect(image.value("imageRect"));
            const auto caption = rect(image.value("captionRect"));
            QVERIFY(pixels.isValid() && caption.isValid());
            QVERIFY(pixels.width() <= sample->size.width());
            QVERIFY(pixels.height() <= sample->size.height());
            if (sample->size.width() <= 700 && sample->size.height() <= 400)
                QCOMPARE(pixels.size(), sample->size);
            QVERIFY(TestSupport::countColor(sheet.copy(pixels), sample->color) >
                    pixels.width() * pixels.height() * 0.95);
            const auto scaledHeight =
                qreal(sample->size.height()) * pixels.width() / sample->size.width();
            QVERIFY(qAbs(pixels.height() - scaledHeight) <= 1.0);
            QVERIFY(pixels.top() > heading.bottom());
            const int row = image.value("row").toInt();
            const auto center = pixels.center().y();
            if (rowCenters.contains(row))
                QVERIFY(qAbs(rowCenters.value(row) - center) <= 1);
            else
                rowCenters.insert(row, center);
            QVERIFY(caption.width() >= pixels.width());
            QVERIFY(caption.top() > pixels.bottom());
            QVERIFY(caption.top() - pixels.bottom() <= caption.height());
            const auto bounds = pixels.united(caption);
            content |= bounds;
            QVERIFY(QRect(0, 0, sheetWidth, sheetHeight).contains(bounds));
            for (const auto &other : occupied)
                QVERIFY(!bounds.intersects(other));
            occupied.append(bounds);
            previousBottom = qMax(previousBottom, bounds.bottom());
            wrapped |= image.value("row").toInt() > 0;
        }
        QVERIFY(!QImage(output.filePath(section.value("file").toString())).isNull());
    }
    QVERIFY(remaining.isEmpty());
    QVERIFY(wrapped);
    QVERIFY(content.left() > 0);
    QCOMPARE(sheetWidth - content.right() - 1, content.left());
    const auto margin = sheet.copy(0, 0, 8, 8);
    const QColor background(theme == "dark" ? "#353f50" : "#c4cdd9");
    QVERIFY(TestSupport::countColor(margin, background) > margin.width() * margin.height() / 2);
} catch (const std::exception &error) {

    QFAIL(error.what());
}

void ApplicationGuiTests::uiGalleryCaptureFailuresStopImmediately() {
    QTemporaryDir output;
    QVERIFY(output.isValid());
    Gallery gallery(output.path());
    bool continued = false;
    const auto sequence = [&] {
        gallery.addReference(Module::Workspace, QStringLiteral("Missing"), "missing.png");
        continued = true;
        gallery.writeSheet();
    };
    QVERIFY_EXCEPTION_THROWN(sequence(), std::runtime_error);
    QVERIFY(!continued);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::white);
    QVERIFY(image.save(output.filePath("sample.png")));
    gallery.addReference(Module::Workspace, QStringLiteral("Sample"), "sample.png");
    QVERIFY(QDir(output.path()).mkpath("ui-review.png"));
    QVERIFY_EXCEPTION_THROWN(gallery.writeSheet(), std::runtime_error);
    QVERIFY(!QFileInfo::exists(output.filePath("ui-review.json")));

    QTemporaryDir blocked;
    QVERIFY(blocked.isValid());
    QFile file(blocked.filePath("modules"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    Gallery failedCapture(blocked.path());
    QVERIFY_EXCEPTION_THROWN(
        failedCapture.addQuickFrame(image, Module::Workspace, QStringLiteral("Cannot save")),
        std::runtime_error);
    QVERIFY(!QFileInfo::exists(blocked.filePath("ui-review.json")));
}
