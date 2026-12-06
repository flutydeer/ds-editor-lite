"""Render two native-resolution screenshots and their visible pixel differences."""

from functools import lru_cache
from math import ceil, log1p, sqrt

from PIL import ExifTags, Image, ImageDraw, ImageFilter, ImageFont, ImageOps

from ui_gallery_pixels import CONTENT_CAPTURE_PAIRS, connected_regions, pixel_delta


INK = "#192839"
MUTED = "#44566a"
OUTLINE = "#fe2489"
PANEL = "#dce2e7"
BOX_GAP = 4
MIN_BOX = 17
LOG_RANGE = log1p(255)


def open_screenshot(path):
    with Image.open(path) as source:
        if getattr(source, "n_frames", 1) != 1:
            raise ValueError(f"Expected one still frame in {path}")
        if source.getexif().get(ExifTags.Base.Orientation, 1) != 1:
            return ImageOps.exif_transpose(source).convert("RGBA")
        return source.convert("RGBA")


@lru_cache(maxsize=1)
def fonts():
    # The bundled Latin font also works on machines without CJK fonts.
    for name in ("msyh.ttc", "/System/Library/Fonts/PingFang.ttc",
                 "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc"):
        try:
            return ImageFont.truetype(name, 20), ImageFont.truetype(name, 15), True
        except OSError:
            continue
    return ImageFont.load_default(size=20), ImageFont.load_default(size=15), False


def gray_level(luminance):
    # Encode the requested linear-light luminance for a standard sRGB display.
    srgb = 12.92 * luminance if luminance <= 0.0031308 else 1.055 * luminance ** (1 / 2.4) - 0.055
    return round(255 * srgb)


LOG_GRAY = tuple(gray_level(log1p(value) / LOG_RANGE) for value in range(256))


def hatching(size, phase=0):
    area = Image.new("L", size, 68)
    pen = ImageDraw.Draw(area)
    for x in range(-phase % 8, area.width + area.height, 8):
        pen.line((x, 0, x - area.height, area.height), fill=153)
    return area


def percentage(count, total):
    value = 100 * count / total
    if 0 < value < 0.0001:
        return "<0.0001%"
    return f"{value:.4f}".rstrip("0").rstrip(".") + "%"


def composite_source(image):
    if image.getchannel("A").getextrema()[0] == 255:
        return image.convert("RGB")
    backdrop = Image.new("RGB", image.size, "#edf0f3")
    draw = ImageDraw.Draw(backdrop)
    for y in range(0, image.height, 12):
        for x in range(12 * ((y // 12) % 2), image.width, 24):
            draw.rectangle((x, y, x + 11, y + 11), fill="#cdd5dc")
    backdrop.paste(image, mask=image.getchannel("A"))
    return backdrop


def difference_boxes(mask):
    bounds = mask.getbbox()
    if bounds is None:
        return []
    inset = MIN_BOX // 2
    marked = ImageOps.expand(mask.crop(bounds), border=inset)
    marked = marked.filter(ImageFilter.MaxFilter(2 * BOX_GAP + 1))
    boxes = []
    for region in connected_regions(marked):
        dx = max(0, MIN_BOX - (region.right - region.left))
        dy = max(0, MIN_BOX - (region.bottom - region.top))
        boxes.append((region.left - dx // 2, region.top - dy // 2,
                      region.right - 1 + (dx + 1) // 2, region.bottom - 1 + (dy + 1) // 2))
    # Merge touching frames to a fixed point. A separate box inside a frame can still
    # point out a one-pixel change inside a window whose border also changed.
    while len(boxes) > 1:
        frames = Image.new("L", marked.size)
        pen = ImageDraw.Draw(frames)
        for box in boxes:
            pen.rectangle(box, outline=255)
        merged = [(r.left, r.top, r.right - 1, r.bottom - 1) for r in connected_regions(frames)]
        if len(merged) == len(boxes):
            break
        boxes = merged
    x, y = bounds[0] - inset, bounds[1] - inset
    return sorted((left + x, top + y, right + x, bottom + y)
                  for left, top, right, bottom in boxes)


def rectangle_at(pen, origin, box, **style):
    x, y = origin
    left, top, right, bottom = box
    pen.rectangle((x + left, y + top, x + right, y + bottom), **style)


def make_sheet(old_path, new_path, output, threshold, *, title="", labels=("", ""),
               old_method="", new_method=""):
    old, new = open_screenshot(old_path), open_screenshot(new_path)
    common = (min(old.width, new.width), min(old.height, new.height))
    overlap = (0, 0, *common)
    delta = pixel_delta(old.crop(overlap), new.crop(overlap))
    histogram = delta.histogram()
    total = common[0] * common[1]
    changed = total - histogram[0]
    marked_pixels = sum(histogram[threshold + 1:])
    mask = delta.point([255 if value > threshold else 0 for value in range(256)])
    boxes = difference_boxes(mask)
    peak = delta.getextrema()[1]
    mean = sum(value * count for value, count in enumerate(histogram)) / total
    rms = sqrt(sum(value * value * count for value, count in enumerate(histogram)) / total)
    old_only = old.width * old.height - total
    new_only = new.width * new.height - total
    outside_scope = bool(old_method and new_method and old_method != new_method
                         and frozenset((old_method, new_method)) not in CONTENT_CAPTURE_PAIRS)

    heading, body, zh = fonts()
    if zh:
        metrics = (f"差异像素  {changed:,} / {total:,}（{percentage(changed, total)}）"
                   f"     最大色差  {peak}     平均色差  {mean:.3f}     均方根色差  {rms:.3f}")
        area = (f"左上角对齐    重叠区域  {common[0]} × {common[1]} px"
                f"     仅旧版  {old_only:,} px     仅新版  {new_only:,} px")
        legend = (f"色差框  {len(boxes)} 个（Δ > {threshold}）", "单侧范围", "像素色差 Δ · 对数色阶")
        panels = ("旧版", "新版", "像素差异")
        capture = "采集范围可能不同" if outside_scope else "采集方式"
    else:
        metrics = (f"Changed  {changed:,} / {total:,} ({percentage(changed, total)})"
                   f"     Peak  {peak}     Mean  {mean:.3f}     RMS  {rms:.3f}")
        area = (f"Top-left aligned    Overlap  {common[0]} x {common[1]} px"
                f"     Old only  {old_only:,} px     New only  {new_only:,} px")
        legend = (f"Boxes  {len(boxes)} (delta > {threshold})", "Unpaired area", "Pixel delta (log scale)")
        panels = ("Old", "New", "Pixel difference")
        capture = "Capture scopes may differ" if outside_scope else "Capture methods"
    lines = [(title or ("UI 差异核验" if zh else "UI screenshot comparison"), heading, INK)]
    if any(labels):
        versions = "     ".join(f"{panel}  {label}" for panel, label in zip(panels, labels) if label)
        lines.append((versions, body, MUTED))
    lines.extend([(metrics, body, INK), (area, body, MUTED)])
    if old_method and new_method and old_method != new_method:
        lines.append((f"{capture}    {old_method}  →  {new_method}", body, MUTED))

    extent = (max(old.width, new.width), max(old.height, new.height))
    margin, gap = 16, 12
    line_width = max(font.getlength(line) for line, font, _ in lines)
    # Leave room for the legend even when comparing single controls or icons.
    border = MIN_BOX // 2 + 2
    tile_width = max(extent[0] + 2 * border, 240, ceil((line_width - 2 * gap) / 3))
    width = 2 * margin + 3 * tile_width + 2 * gap
    top = 22 + 26 * len(lines) + 52
    tile_height = extent[1] + 2 * border
    sheet = Image.new("RGB", (width, top + tile_height + margin), "#f4f6f8")
    pen = ImageDraw.Draw(sheet)
    for i, (line, font, color) in enumerate(lines):
        pen.text((margin, 10 + i * 26), line, font=font, fill=color)

    legend_y = 15 + 26 * len(lines)
    x = margin
    pen.rectangle((x, legend_y + 4, x + 13, legend_y + 15), outline=OUTLINE, width=2)
    pen.text((x + 19, legend_y), legend[0], font=body, fill=MUTED)
    x += 34 + ceil(body.getlength(legend[0]))
    if old_only or new_only:
        sheet.paste(hatching((14, 12)), (x, legend_y + 4))
        pen.text((x + 19, legend_y), legend[1], font=body, fill=MUTED)
        x += 34 + ceil(body.getlength(legend[1]))
    pen.text((x, legend_y), legend[2], font=body, fill=MUTED)
    x += ceil(body.getlength(legend[2])) + 14
    bar_width = min(340, width - x - margin - 16)
    ramp = Image.new("L", (bar_width, 1))
    ramp.putdata([gray_level(i / (bar_width - 1)) for i in range(bar_width)])
    sheet.paste(ramp.resize((bar_width, 9)), (x, legend_y))
    for value in (0, 1, 4, 16, 64, 255):
        tick = x + round((bar_width - 1) * log1p(value) / LOG_RANGE)
        pen.line((tick, legend_y + 9, tick, legend_y + 12), fill=MUTED)
        pen.text((tick, legend_y + 14), str(value), font=body, fill=MUTED, anchor="mt")

    origins = []
    for i, (label, size) in enumerate(zip(panels, (old.size, new.size, extent))):
        left = margin + i * (tile_width + gap)
        pen.text((left, top - 25), f"{label}    {size[0]} × {size[1]}", font=body, fill=INK)
        pen.rectangle((left, top, left + tile_width - 1, top + tile_height - 1), fill=PANEL)
        origins.append((left + (tile_width - extent[0]) // 2, top + border))
    for image, origin in zip((old, new), origins):
        sheet.paste(composite_source(image), origin)
    sheet.paste(delta.point(LOG_GRAY), origins[2])
    for box in boxes:
        for origin in origins[:2]:
            rectangle_at(pen, origin, box, outline=OUTLINE, width=2)
    for image, origin in zip((old, new), origins):
        strips = []
        if image.width > common[0]:
            strips.append((common[0], 0, image.width - 1, image.height - 1))
        if image.height > common[1]:
            strips.append((0, common[1], common[0] - 1, image.height - 1))
        for box in strips:
            left, y, right, bottom = box
            patch = hatching((right - left + 1, bottom - y + 1), left + y)
            sheet.paste(patch, (origins[2][0] + left, origins[2][1] + y))
            rectangle_at(pen, origin, box, outline=OUTLINE)

    output.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(output, format="PNG", compress_level=4)
    return {"oldSize": old.size, "newSize": new.size, "overlapSize": common,
            "overlapPixels": total, "changedPixels": changed, "markedPixels": marked_pixels,
            "maximumDelta": peak, "meanDelta": mean, "rmsDelta": rms, "boxes": boxes, "oldOnlyPixels": old_only,
            "newOnlyPixels": new_only, "captureScopeChanged": outside_scope}
