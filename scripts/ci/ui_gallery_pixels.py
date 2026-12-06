"""Review native-resolution screenshot pairs after the gallery has been verified."""

from collections import Counter
from dataclasses import dataclass
import json
import os
from pathlib import Path
import re
from urllib.parse import quote

from PIL import Image, ImageChops, ImageDraw, ImageOps


CONTENT_CAPTURE_PAIRS = {
    frozenset(("qt-widget-content", "qt-quick-window")),
    frozenset(("qt-widget-client", "qt-quick-client")),
}
DIALOG_COLOR_REFERENCE = ("01-workspace", "About")
DIALOG_COLOR_SCENES = {
    DIALOG_COLOR_REFERENCE,
    ("01-workspace", "Unsaved project confirmation"),
    ("02-tracks", "Edit tempo"),
    ("08-settings", "Restart prompt"),
}
CHANGED_RUN = re.compile(rb"[\x04-\xff]+")
STRONG_DELTA = bytes(int(delta > 8) for delta in range(256))
REGION_LIMIT = 12


def capture_methods_match(before, after):
    return before == after or frozenset((before, after)) in CONTENT_CAPTURE_PAIRS


def scene_index(report):
    scenes = {}
    for section in report["sections"]:
        for item in section["images"]:
            key = (section["id"], item["caption"])
            assert key not in scenes, f"Duplicate gallery scene: {key}"
            scenes[key] = item
    return scenes


def open_png(path):
    with Image.open(path, formats=["PNG"]) as image:
        return image.convert("RGBA")


@dataclass(eq=False)
class Region:
    left: int
    top: int
    right: int
    bottom: int
    pixels: int
    strong_pixels: int
    peak: int
    parent: "Region | None" = None

    def root(self):
        region = self
        while region.parent is not None:
            region = region.parent
        return region

    def merge(self, other):
        self.left = min(self.left, other.left)
        self.top = min(self.top, other.top)
        self.right = max(self.right, other.right)
        self.bottom = max(self.bottom, other.bottom)
        self.pixels += other.pixels
        self.strong_pixels += other.strong_pixels
        self.peak = max(self.peak, other.peak)
        other.parent = self

    def worth_reviewing(self):
        width = self.right - self.left
        height = self.bottom - self.top
        # Keep connected lines as well as filled regions, even at a low global percentage.
        return (self.strong_pixels >= 32
                or self.pixels >= 32 and max(width, height) >= 32
                or self.pixels >= 64 and 4 * self.pixels >= width * height)

    def describe(self):
        return {
            "bounds": [self.left, self.top, self.right - self.left, self.bottom - self.top],
            "pixels": self.pixels,
            "pixelsOver8": self.strong_pixels,
            "maximumChannelDelta": self.peak,
        }


def connected_regions(delta):
    """Yield eight-connected components of levels 4..255, including binary masks."""
    width, height = delta.size
    pixels = delta.tobytes()
    previous_runs = []
    active = set()
    for y in range(height):
        row_start = y * width
        runs = []
        previous_index = 0
        for match in CHANGED_RUN.finditer(pixels, row_start, row_start + width):
            left, right = match.start() - row_start, match.end() - row_start
            values = match.group()
            region = Region(left, y, right, y + 1, right - left,
                            values.translate(STRONG_DELTA).count(1), max(values))
            while (previous_index < len(previous_runs)
                   and previous_runs[previous_index][1] < left):
                previous_index += 1
            index = previous_index
            # Touching runs in adjacent rows share a pixel edge or corner.
            while index < len(previous_runs) and previous_runs[index][0] <= right:
                other = previous_runs[index][2].root()
                if region is not other:
                    other.merge(region)
                    region = other
                index += 1
            runs.append((left, right, region))
        next_active = {region.root() for _, _, region in runs}
        yield from (region for region in active if region.parent is None and region not in next_active)
        active, previous_runs = next_active, runs
    yield from active


def changed_regions(delta):
    return sorted((region for region in connected_regions(delta) if region.worth_reviewing()),
                  key=lambda region: (-region.pixels, -region.strong_pixels, region.top, region.left))


def pixel_delta(before, after):
    # Compare visible color and alpha without counting the hidden RGB of transparent pixels.
    assert before.size == after.size
    channels = [ImageChops.difference(a, b)
                for a, b in zip(before.convert("RGBa").split(), after.convert("RGBa").split())]
    maximum = channels[0]
    for channel in channels[1:]:
        maximum = ImageChops.lighter(maximum, channel)
    return maximum


def write_highlight(output, delta, regions):
    highlight = ImageOps.colorize(delta.point(lambda value: min(255, value * 8)),
                                  "#131820", "#ffcc66")
    draw = ImageDraw.Draw(highlight)
    for region in regions:
        draw.rectangle((region.left - 1, region.top - 1, region.right, region.bottom),
                       outline="#45deff")
    output.parent.mkdir(parents=True, exist_ok=True)
    highlight.save(output)


def dialog_body(image):
    # The interior excludes system frames, shadows and most title/footer chrome.
    width, height = image.size
    return image.crop((width * 12 // 100, height * 23 // 100,
                       width * 88 // 100, height * 70 // 100))


def body_color(reference_image):
    body = dialog_body(reference_image)
    solid_colors = ((count, rgb) for count, (*rgb, alpha)
                    in body.getcolors(body.width * body.height) if alpha >= 253)
    _, color = max(solid_colors, default=(0, None))
    assert color is not None, "The About reference has no opaque interior for the dialog theme check"
    return color


def color_coverage(body, color):
    red, green, blue, alpha = body.split()
    match = alpha.point(lambda value: 255 if value >= 253 else 0)
    for channel, expected in zip((red, green, blue), color):
        channel_match = channel.point(lambda value: 255 if abs(value - expected) <= 2 else 0)
        match = ImageChops.darker(match, channel_match)
    return match.histogram()[255] / (body.width * body.height)


def check_dialog_color(before, after, color):
    reference = color_coverage(dialog_body(before), color)
    candidate = color_coverage(dialog_body(after), color)
    # All four controls have at least 20% reference coverage in the archived CI runs.
    minimum = max(0.15, reference * 0.6)
    return {"expectedColor": "#{:02X}{:02X}{:02X}".format(*color),
            "referenceCoverage": round(reference, 4),
            "coverage": round(candidate, 4), "minimumCoverage": round(minimum, 4),
            "passed": reference >= 0.15 and candidate >= minimum}


def report_path(path, output):
    try:
        return Path(os.path.relpath(path, output)).as_posix()
    except ValueError:
        return path.resolve().as_posix()


def collect_review(directory, captures, reference, originals, output, theme, *,
                   differences=None, check_dialogs=True):
    rows, added, missing, errors = [], [], [], []
    color_reference = originals.get(DIALOG_COLOR_REFERENCE) if check_dialogs else None
    expected_color = (body_color(open_png(reference / color_reference["file"]))
                      if color_reference else None)
    for number, (key, original) in enumerate(sorted(originals.items())):
        module, caption = key
        if key not in captures:
            missing.append({"module": module, "caption": caption})
            errors.append(f"Missing screenshot for {module}: {caption}")
            continue
        capture = captures[key]
        before_path, after_path = reference / original["file"], directory / capture["file"]
        before, after = open_png(before_path), open_png(after_path)
        reference_method, method = original["captureMethod"], capture["captureMethod"]
        method_matches = capture_methods_match(reference_method, method)
        row = {
            "module": module,
            "caption": caption,
            "reference": report_path(before_path, output),
            "candidate": report_path(after_path, output),
            "referenceSize": list(before.size),
            "size": list(after.size),
            "referenceMethod": reference_method,
            "captureMethod": method,
            "comparableCapture": method_matches,
        }
        if differences is not None:
            difference = directory / differences[key]
            with Image.open(difference, formats=["PNG"]) as image:
                image.verify()
            row["difference"] = report_path(difference, output)
        if before.size != after.size:
            row["status"] = "size-changed"
        elif not method_matches:
            row["status"] = "capture-changed"
        else:
            delta = pixel_delta(before, after)
            histogram = delta.histogram()
            regions = changed_regions(delta) if sum(histogram[4:]) else []
            row["differingPixels"] = sum(histogram[1:])
            row["pixelsOver8"] = sum(histogram[9:])
            row["maximumChannelDelta"] = delta.getextrema()[1]
            row["regionCount"] = len(regions)
            row["regions"] = [region.describe() for region in regions[:REGION_LIMIT]]
            if regions:
                row["status"] = "review"
                highlight = Path("regions") / f"{number:03d}.png"
                write_highlight(output / highlight, delta, regions[:REGION_LIMIT])
                row["highlight"] = highlight.as_posix()
            else:
                row["status"] = "minor" if row["differingPixels"] else "identical"
        if expected_color is not None and key in DIALOG_COLOR_SCENES:
            check = check_dialog_color(before, after, expected_color)
            row["dialogBody"] = check
            if not check["passed"]:
                errors.append(f"{module}: {caption} dialog body {check['expectedColor']} "
                              f"covers {check['coverage']:.1%}, expected at least "
                              f"{check['minimumCoverage']:.1%} "
                              f"(reference {check['referenceCoverage']:.1%})")
        rows.append(row)
    for module, caption in sorted(captures.keys() - originals.keys()):
        added.append({"module": module, "caption": caption,
                      "candidate": report_path(directory / captures[module, caption]["file"], output)})
    return {"theme": theme, "compared": rows, "missing": missing, "added": added, "errors": errors}


def save_review(result, output):
    output.mkdir(parents=True, exist_ok=True)
    (output / "review.json").write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n",
                                        encoding="utf-8")
    write_summary(result, output / "review.md")


def review_pixels(directory, report, reference, originals, output, *,
                  differences=None, review_clients=False):
    captures = scene_index(report)
    theme = report["theme"]
    result = collect_review(directory, captures, reference, originals, output, theme,
                            differences=differences)
    if review_clients:
        original_clients = {key for key, item in originals.items() if "clientFile" in item}
        captured_clients = {key for key, item in captures.items() if "clientFile" in item}
        common = original_clients & captured_clients
        only_one_capture = original_clients ^ captured_clients
        if common or only_one_capture:
            def client_images(items):
                return {key: {"file": items[key]["clientFile"],
                              "captureMethod": items[key]["clientCaptureMethod"]}
                        for key in common}

            clients = collect_review(directory, client_images(captures), reference,
                                     client_images(originals), output / "clients", theme,
                                     check_dialogs=False)
            clients["unpaired"] = [{"module": module, "caption": caption}
                                   for module, caption in sorted(only_one_capture)]
            save_review(clients, output / "clients")
            result["clientReview"] = "clients/review.md"
    save_review(result, output)
    counts = Counter(row["status"] for row in result["compared"])
    print("Pixel review " + ", ".join(f"{count} {state}" for state, count in sorted(counts.items()))
          + f", {len(result['added'])} added. See {output / 'review.md'}")
    if result["errors"]:
        raise AssertionError("\n".join(result["errors"]))
    return result


def write_summary(result, path):
    def link(label, destination):
        return f"[{label}]({quote(destination, safe='/:')})"

    def order(row):
        failure = not row.get("dialogBody", {}).get("passed", True)
        state = ("size-changed", "capture-changed", "review", "minor", "identical").index(row["status"])
        return not failure, state, -row.get("pixelsOver8", 0)

    lines = [f"# {result['theme'].capitalize()} gallery pixel review", ""]
    if "clientReview" in result:
        lines.extend([link("Client-area comparison", result["clientReview"]), ""])
    for error in result["errors"]:
        lines.append(f"- **Failed** {error}")
    if result["errors"]:
        lines.append("")
    lines.extend(["| Scene | Result | Original / current dimensions | Evidence |",
                  "| --- | --- | --- | --- |"])
    for row in sorted(result["compared"], key=order):
        dimensions = " / ".join(" × ".join(map(str, row[field]))
                                for field in ("referenceSize", "size"))
        evidence = [link("Original", row["reference"]), link("Current", row["candidate"])]
        for key, title in (("difference", "Raw diff"), ("highlight", "Regions")):
            if key in row:
                evidence.append(link(title, row[key]))
        result_name = row["status"].replace("-", " ")
        if row["referenceMethod"] != row["captureMethod"]:
            result_name += f" ({row['referenceMethod']} → {row['captureMethod']})"
        if row.get("regions"):
            bounds = ", ".join(map(str, row["regions"][0]["bounds"]))
            result_name += f" ({row['regionCount']} regions, largest at {bounds})"
        lines.append(f"| {row['module']}: {row['caption']} | {result_name} | "
                     f"{dimensions} | {' · '.join(evidence)} |")
    for row in result["added"]:
        lines.append(f"| {row['module']}: {row['caption']} | Added | — | "
                     f"{link('Current', row['candidate'])} |")
    for row in result["missing"]:
        lines.append(f"| {row['module']}: {row['caption']} | Missing | — | — |")
    for row in result.get("unpaired", []):
        lines.append(f"| {row['module']}: {row['caption']} | One client capture | — | — |")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
