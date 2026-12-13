#include "EditorCanvasRaster.h"
#include "EditorCanvasFrame.h"
#include "EditorRasterRanges.h"

#include <QHash>
#include <QPainter>
#include <QVector4D>
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace {
    int multiply(int channel, int factor) {
        const auto product = channel * factor + 128;
        return (product + (product >> 8)) >> 8;
    }

    QRgb sourceOver(QRgb source, QRgb destination) {
        const auto inverse = 255 - qAlpha(source);
        return qRgba(qRed(source) + multiply(qRed(destination), inverse),
                     qGreen(source) + multiply(qGreen(destination), inverse),
                     qBlue(source) + multiply(qBlue(destination), inverse),
                     qAlpha(source) + multiply(qAlpha(destination), inverse));
    }

    QRgb pixelColor(const QVector4D &color, float coverage) {
        const auto factor = 255.0f * std::clamp(coverage, 0.0f, 1.0f);
        return qRgba(qRound(color.x() * factor), qRound(color.y() * factor),
                     qRound(color.z() * factor), qRound(color.w() * factor));
    }

    void fillSpan(QRgb *first, QRgb *last, QRgb color) {
        if (qAlpha(color) == 255) {
            std::fill(first, last, color);
        } else if (qAlpha(color)) {
            for (; first < last; ++first)
                *first = sourceOver(color, *first);
        }
    }

    int firstSample(qreal edge, int limit) {
        return int(std::clamp(std::ceil(edge - 0.5), 0.0, qreal(limit)));
    }

    QVector4D colorOf(const EditorRhiSolidVertex &v) {
        return {v.r, v.g, v.b, v.a};
    }

    bool sameInk(const EditorRhiSolidVertex &a, const EditorRhiSolidVertex &b) {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a &&
               a.coverage == b.coverage;
    }

    bool solidRect(std::span<const EditorRhiSolidVertex> v) {
        return v.size() >= 6 && v[0].y == v[1].y && v[1].x == v[2].x &&
               v[3].x == v[0].x && v[3].y == v[0].y && v[4].x == v[2].x &&
               v[4].y == v[2].y && v[5].x == v[0].x && v[5].y == v[2].y &&
               v[2].x >= v[0].x && v[2].y >= v[0].y &&
               std::all_of(v.begin() + 1, v.begin() + 6, [&](const auto &b) {
                   return sameInk(v.front(), b);
               });
    }

    void drawTriangle(QImage &image, const QPointF &camera, const EditorRhiSolidVertex &a,
                      const EditorRhiSolidVertex &b, const EditorRhiSolidVertex &c) {
        const QPointF pa = QPointF(a.x, a.y) - camera;
        const QPointF pb = QPointF(b.x, b.y) - camera;
        const QPointF pc = QPointF(c.x, c.y) - camera;
        const auto ab = pb - pa, ac = pc - pa;
        const auto area = ab.x() * ac.y() - ab.y() * ac.x();
        if (area == 0.0)
            return;
        const auto y1 = firstSample(std::min({pa.y(), pb.y(), pc.y()}), image.height());
        const auto y2 = firstSample(std::max({pa.y(), pb.y(), pc.y()}), image.height());
        const auto uniform = sameInk(a, b) && sameInk(a, c);
        const auto ca = colorOf(a), cb = colorOf(b) - ca, cc = colorOf(c) - ca;
        const auto solid = pixelColor(ca, a.coverage);
        const auto stepB = ac.y() / area, stepC = -ab.y() / area;
        const std::array edges{pa, pb, pc};
        for (int y = y1; y < y2; ++y) {
            const qreal cy = y + 0.5;
            qreal left = image.width(), right = 0.0;
            for (size_t i = 0; i < edges.size(); ++i) {
                const auto &start = edges[i], &end = edges[(i + 1) % edges.size()];
                if (cy < std::min(start.y(), end.y()) || cy >= std::max(start.y(), end.y()))
                    continue;
                const auto x = start.x() + (cy - start.y()) * (end.x() - start.x()) /
                                               (end.y() - start.y());
                left = std::min(left, x);
                right = std::max(right, x);
            }
            const auto x1 = firstSample(left, image.width());
            const auto x2 = firstSample(right, image.width());
            if (x1 >= x2)
                continue;
            auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
            if (uniform) {
                fillSpan(row + x1, row + x2, solid);
                continue;
            }
            const auto cyOffset = cy - pa.y();
            const auto cxOffset = x1 + 0.5 - pa.x();
            auto wb = (cxOffset * ac.y() - cyOffset * ac.x()) / area;
            auto wc = (ab.x() * cyOffset - ab.y() * cxOffset) / area;
            for (int x = x1; x < x2; ++x, wb += stepB, wc += stepC) {
                const auto coverage = a.coverage + (b.coverage - a.coverage) * float(wb) +
                                      (c.coverage - a.coverage) * float(wc);
                const auto color = ca + cb * float(wb) + cc * float(wc);
                row[x] = sourceOver(pixelColor(color, coverage), row[x]);
            }
        }
    }

    void drawBars(QImage &image, const QPointF &camera, const QVector<EditorRhiBar> &bars) {
        const auto bottom = camera.y() + image.height();
        auto *pixels = image.bits();
        const auto stride = image.bytesPerLine();
        for (const auto &bar : bars) {
            if (bar.bottom <= camera.y() || bar.top >= bottom)
                continue;
            const auto x1 = firstSample(bar.left - camera.x(), image.width());
            const auto x2 = firstSample(bar.right - camera.x(), image.width());
            if (x1 >= x2)
                continue;
            const auto y1 = firstSample(bar.top - camera.y(), image.height());
            const auto y2 = firstSample(bar.bottom - camera.y(), image.height());
            const auto tint = QColor::fromRgba64(bar.color);
            const auto alpha = tint.alphaF();
            const auto color = pixelColor({tint.redF() * alpha, tint.greenF() * alpha,
                                           tint.blueF() * alpha, alpha}, 1.0f);
            for (int y = y1; y < y2; ++y) {
                auto *row = reinterpret_cast<QRgb *>(pixels + y * stride);
                fillSpan(row + x1, row + x2, color);
            }
        }
    }

    void drawSolids(QImage &image, const QPointF &camera, std::span<const EditorRhiSolidVertex> v) {
        const auto top = camera.y(), bottom = top + image.height();
        auto *pixels = image.bits();
        const auto stride = image.bytesPerLine();
        while (v.size() >= 3) {
            // Each strip owns complete scanlines. Reject triangles before classifying quads.
            if ((v[0].y < top && v[1].y < top && v[2].y < top) ||
                (v[0].y > bottom && v[1].y > bottom && v[2].y > bottom)) {
                v = v.subspan(3);
                continue;
            }
            if (solidRect(v)) {
                const auto &first = v[0], &last = v[2];
                v = v.subspan(6);
                const auto x1 = firstSample(first.x - camera.x(), image.width());
                const auto x2 = firstSample(last.x - camera.x(), image.width());
                if (x1 >= x2)
                    continue;
                const auto y1 = firstSample(first.y - camera.y(), image.height());
                const auto y2 = firstSample(last.y - camera.y(), image.height());
                const auto color = pixelColor(colorOf(first), first.coverage);
                for (int y = y1; y < y2; ++y) {
                    auto *row = reinterpret_cast<QRgb *>(pixels + y * stride);
                    fillSpan(row + x1, row + x2, color);
                }
            } else {
                drawTriangle(image, camera, v[0], v[1], v[2]);
                v = v.subspan(3);
            }
        }
    }

    QColor unpremultiplied(const float color[4]) {
        const auto a = color[3];
        return a > 0.0f ? QColor::fromRgbF(color[0] / a, color[1] / a, color[2] / a, a)
                        : QColor(Qt::transparent);
    }

    void drawRounded(QImage &image, const QPointF &camera,
                     std::span<const EditorRoundedRectVertex> vertices) {
        QPainter painter;
        for (size_t i = 0; i + 5 < vertices.size(); i += 6) {
            const auto &v = vertices[i];
            const auto top = (v.y - camera.y()) - v.localY - v.halfHeight;
            const auto margin = v.halfPenWidth + 1.0;
            if (top - margin >= image.height() || top + 2.0 * v.halfHeight + margin <= 0)
                continue;
            if (!painter.isActive()) {
                painter.begin(&image);
                painter.setRenderHint(QPainter::Antialiasing);
            }
            const QRectF rect((v.x - camera.x()) - v.localX - v.halfWidth,
                              top, 2.0 * v.halfWidth, 2.0 * v.halfHeight);
            painter.setPen(Qt::NoPen);
            painter.setBrush(unpremultiplied(v.fill));
            painter.drawRoundedRect(rect, v.radius, v.radius);
            if (v.halfPenWidth > 0.0f && v.border[3] > 0.0f) {
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(unpremultiplied(v.border), 2.0 * v.halfPenWidth));
                painter.drawRoundedRect(rect, v.radius, v.radius);
            }
        }
    }

    int glyphChannel(int background, int ink, qreal mask, qreal opacity) {
        return qRound(background + (ink - background) * mask * opacity / 255.0);
    }

    void drawText(QImage &image, const QPointF &camera, const EditorRhiTextureBatch &batch,
                  const EditorRhiDrawCommand &command) {
        const auto &atlas = batch.image;
        if (atlas.isNull())
            return;
        const int lastColumn = atlas.width() - 1;
        const int lastRow = atlas.height() - 1;
        const auto ink = command.color.rgb();
        for (auto i = command.vertexOffset; i + 5 < command.vertexOffset + command.vertexCount;
             i += 6) {
            const auto &a = batch.vertices.at(i), &b = batch.vertices.at(i + 2);
            if (b.y <= camera.y() || a.y >= camera.y() + image.height())
                continue;
            const auto left = a.x - camera.x(), top = a.y - camera.y();
            const auto right = b.x - camera.x(), bottom = b.y - camera.y();
            if (right <= left || bottom <= top)
                continue;
            const auto x1 = firstSample(left, image.width());
            const auto x2 = firstSample(right, image.width());
            const auto y1 = firstSample(top, image.height());
            const auto y2 = firstSample(bottom, image.height());
            if (x1 >= x2 || y1 >= y2)
                continue;
            const auto xScale = (b.u - a.u) * atlas.width() / (right - left);
            const auto yScale = (b.v - a.v) * atlas.height() / (bottom - top);
            const auto startU = a.u * atlas.width() + (x1 + 0.5 - left) * xScale - 0.5;
            const auto startV = a.v * atlas.height() + (y1 + 0.5 - top) * yScale - 0.5;
            const auto mix = [ink, opacity = a.a](QRgb dst, qreal r, qreal g, qreal b) {
                return qRgba(glyphChannel(qRed(dst), qRed(ink), r, opacity),
                             glyphChannel(qGreen(dst), qGreen(ink), g, opacity),
                             glyphChannel(qBlue(dst), qBlue(ink), b, opacity), qAlpha(dst));
            };
            // Pixel-aligned glyphs and masks already contain device-pixel coverage.
            const auto uPixel = qRound(startU), vPixel = qRound(startV);
            constexpr qreal tolerance = 1.0e-5;
            const bool aligned = std::abs(xScale - 1.0) < tolerance &&
                                 std::abs(yScale - 1.0) < tolerance &&
                                 std::abs(startU - uPixel) < tolerance &&
                                 std::abs(startV - vPixel) < tolerance && uPixel >= 0 &&
                                 vPixel >= 0 && uPixel + (x2 - x1) <= atlas.width() &&
                                 vPixel + (y2 - y1) <= atlas.height();
            for (int y = y1; y < y2; ++y) {
                auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
                if (aligned) {
                    const auto *mask = atlas.constScanLine(vPixel + y - y1) + 4 * uPixel;
                    for (int x = x1; x < x2; ++x, mask += 4)
                        if (mask[3])
                            row[x] = mix(row[x], mask[0], mask[1], mask[2]);
                    continue;
                }
                const auto v = std::clamp(startV + (y - y1) * yScale, 0.0, qreal(lastRow));
                const auto v0 = int(v);
                const auto *first = atlas.constScanLine(v0);
                const auto *next = atlas.constScanLine(std::min(v0 + 1, lastRow));
                const auto fy = v - v0;
                auto u = startU;
                for (int x = x1; x < x2; ++x, u += xScale) {
                    const auto sample = std::clamp(u, 0.0, qreal(lastColumn));
                    const auto u0 = int(sample), u1 = std::min(u0 + 1, lastColumn);
                    // Premultiplied masks have zero coverage in every channel at alpha zero.
                    if (!(first[4 * u0 + 3] | first[4 * u1 + 3] |
                          next[4 * u0 + 3] | next[4 * u1 + 3]))
                        continue;
                    const auto fx = sample - u0;
                    // Samples are bytes and the weights are clamped to [0, 1].
                    const auto mask = [&](int channel) {
                        const auto i0 = 4 * u0 + channel, i1 = 4 * u1 + channel;
                        const auto upper = first[i0] + fx * (first[i1] - first[i0]);
                        const auto lower = next[i0] + fx * (next[i1] - next[i0]);
                        return upper + fy * (lower - upper);
                    };
                    row[x] = mix(row[x], mask(0), mask(1), mask(2));
                }
            }
        }
    }

    void drawFrame(QImage &image, int top, const EditorRhiFrameData &frame,
                   const QHash<int, const EditorRhiTextureBatch *> &pages) {
        image.fill(frame.clearColor);
        const auto camera = frame.physicalCameraOffset + QPointF(0, top);
        const std::span solids(frame.solidVertices.constData(), size_t(frame.solidVertices.size()));
        const std::span rounded(frame.roundedRects.constData(), size_t(frame.roundedRects.size()));
        if (frame.drawList.commands.isEmpty())
            drawSolids(image, camera, solids);
        for (const auto &command : frame.drawList.commands) {
            const size_t start = command.vertexOffset, count = command.vertexCount;
            switch (command.type) {
                case EditorRhiDrawCommand::Type::Solid:
                    drawSolids(image, camera, solids.subspan(start, count));
                    break;
                case EditorRhiDrawCommand::Type::Overlay:
                    drawSolids(image, camera, {frame.overlayVertices.constData(),
                                               size_t(frame.overlayVertices.size())});
                    break;
                case EditorRhiDrawCommand::Type::Bars:
                    drawBars(image, camera, frame.bars);
                    break;
                case EditorRhiDrawCommand::Type::RoundedRect:
                    drawRounded(image, camera, rounded.subspan(start, count));
                    break;
                case EditorRhiDrawCommand::Type::Texture:
                    if (const auto page = pages.constFind(command.pageId); page != pages.cend())
                        drawText(image, camera, *page.value(), command);
                    break;
            }
        }
    }
}

QImage rasterizeEditorCanvas(const EditorRhiFrameData &frame, const QSize &size) {
    const auto format = frame.clearColor.alpha() == 255 ? QImage::Format_RGB32
                                                        : QImage::Format_ARGB32_Premultiplied;
    QImage image(size, format);
    if (image.isNull())
        return {};
    QHash<int, const EditorRhiTextureBatch *> pages;
    pages.reserve(frame.textureBatches.size());
    for (const auto &batch : frame.textureBatches)
        pages.insert(batch.pageId, &batch);

    constexpr qint64 pixelsPerStrip = 384 * 1024;
    const auto pixels = qint64(size.width()) * size.height();
    const int count = int(std::min<qint64>(pixels / pixelsPerStrip, 4));
    if (count < 2) {
        drawFrame(image, 0, frame, pages);
        return image;
    }
    auto *bits = image.bits();
    const auto stride = image.bytesPerLine();
    paintEditorRasterRanges(size.height(), count, [&](int top, int bottom) {
        QImage strip(bits + top * stride, size.width(), bottom - top, stride, format);
        drawFrame(strip, top, frame, pages);
    });
    return image;
}
