"""Account for every original PNG in a platform's two gallery captures."""

from collections import Counter
import csv
import json
from pathlib import Path
import struct
from zipfile import ZipFile


def png_size(path):
    with path.open("rb") as stream:
        header = stream.read(24)
    if len(header) != 24 or header[:16] != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR":
        raise ValueError(f"Invalid PNG header: {path}")
    return list(struct.unpack(">II", header[16:24]))


def numbered_references(archives):
    entries = {}
    for path in sorted(archives.glob("*.zip")):
        with ZipFile(path) as archive:
            for theme in ("dark", "light"):
                catalog = json.loads(archive.read(f"{theme}/catalog.json"))
                if (catalog["platform"], catalog["theme"]) != (path.stem, theme):
                    raise ValueError(f"Wrong catalog in {path}: {theme}")
                for module, scenes in catalog["modules"].items():
                    for caption, entry in scenes.items():
                        entries[path.stem, theme, module, caption] = entry
    if not entries:
        raise ValueError(f"No frozen gallery catalogs in {archives}")
    # The numbered comparison sheets use this same platform, theme, module, caption order.
    return {key: (f"{number:04d}", entries[key]) for number, key in enumerate(sorted(entries), 1)}


def size_difference_reason(key, original, capture, before, after, candidate):
    platform, _, module, caption = key
    if ((platform, module, caption) != ("macos", "01-workspace", "Main window - frameless")
            or before != [1152, 802] or after != [1152, 803]
            or original.get("captureMethod") != "screencapturekit-window"
            or capture.get("captureMethod") != original["captureMethod"]):
        return ""
    sidecar = candidate.with_suffix(".json")
    try:
        geometry = json.loads(sidecar.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return ""
    expected = {"platform": "cocoa", "mode": "frameless", "maximized": True, "fullScreen": False,
                "captureMethod": "screencapturekit-window",
                "devicePixelRatio": 1, "frameMargins": [0, 0, 0, 0], "safeAreaMargins": [0, 32, 0, 0],
                "contentsRect": [0, 0, 1024, 675], "titleBarRect": [0, 0, 1024, 40]}
    if isinstance(geometry, dict) and all(geometry.get(name) == value for name, value in expected.items()):
        return ("AppKit maximized the client to 1024x675. The frozen main image has a 1024x674 "
                "client. The 1024x675 client and 1152x803 PNG also occurred before migration in "
                "https://github.com/flutydeer/ds-editor-lite/actions/runs/46018928728")
    return ""


def write_size_report(root, platform, references, captured_themes, summary_path=None):
    from ui_gallery_pixels import scene_index

    columns = ("id", "platform", "theme", "module", "scene", "referenceFile", "currentFile",
               "oldWidth", "oldHeight", "newWidth", "newHeight", "status", "reason")
    counts = Counter()
    differences = []
    with (root / "size-review.csv").open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.DictWriter(stream, columns)
        writer.writeheader()
        for theme in ("dark", "light"):
            prefix = (platform, theme)
            originals = {key[2:]: value for key, value in references.items() if key[:2] == prefix}
            if not originals:
                raise ValueError(f"No reference for {platform}/{theme}")
            captures = {}
            absent = "No current image in a completed capture"
            if theme in captured_themes:
                try:
                    manifest = json.loads((root / theme / "ui-review.json").read_text(encoding="utf-8"))
                    if not manifest["complete"] or manifest["theme"] != theme:
                        raise ValueError(f"Incomplete or incorrect capture manifest: {platform}/{theme}")
                    captures = scene_index(manifest)
                except (OSError, ValueError, KeyError, AssertionError) as error:
                    absent = f"Invalid capture manifest: {error}"
            for module, caption in sorted(originals.keys() | captures.keys()):
                key = module, caption
                number, original = originals.get(key, ("", None))
                capture = captures.get(key)
                row = dict(id=number, platform=platform, theme=theme, module=module, scene=caption,
                           status="same", reason="")
                errors = []
                for entry, folder, side, file_key in (
                        (original, Path("reference") / theme, "old", "referenceFile"),
                        (capture, Path(theme), "new", "currentFile")):
                    if entry is None:
                        continue
                    try:
                        path = folder / entry["file"]
                        row[file_key] = path.as_posix()
                        size = png_size(root / path)
                        row[side + "Width"], row[side + "Height"] = size
                        if "sourceSize" in entry and size != entry["sourceSize"]:
                            raise ValueError(f"PNG size {size} disagrees with its manifest")
                    except (OSError, ValueError, KeyError) as error:
                        errors.append(f"{side} PNG: {error}")
                if errors:
                    row.update(status="unreadable", reason=" / ".join(errors))
                elif not capture:
                    row.update(status="missing", reason=absent)
                elif not original:
                    row.update(status="added", reason="No corresponding frozen reference")
                else:
                    before = [row["oldWidth"], row["oldHeight"]]
                    after = [row["newWidth"], row["newHeight"]]
                    if before != after:
                        reason = size_difference_reason((*prefix, *key), original, capture,
                                                        before, after, root / row["currentFile"])
                        row.update(status="explained" if reason else "unexplained",
                                   reason=reason or "Different original PNG dimensions")
                writer.writerow(row)
                counts[row["status"]] += 1
                if row["status"] != "same":
                    differences.append(row)
                    print(f"  {number or '+'} {platform}/{theme} {caption}: "
                          f"{row.get('oldWidth', '-')}x{row.get('oldHeight', '-')} -> "
                          f"{row.get('newWidth', '-')}x{row.get('newHeight', '-')} "
                          f"[{row['status']}] {row['reason']}", flush=True)
    print(f"PNG size inventory: {sum(counts.values())} scenes, {dict(counts)}. See {root / 'size-review.csv'}")
    if summary_path:
        def cell(value):
            return str(value).replace("|", "\\|").replace("\n", " ")

        with Path(summary_path).open("a", encoding="utf-8") as out:
            out.write(f"### {platform} gallery PNG dimensions\n\n")
            out.write(f"{sum(counts.values())} entries. " + ", ".join(
                f"{counts[k]} {k}" for k in ("same", "explained", "unexplained", "missing", "added", "unreadable"))
                + ". Full inventory in `size-review.csv`.\n\n")
            if differences:
                out.write("| ID | Theme | Scene | Frozen PNG | Current PNG | Result | Evidence |\n"
                          "| --- | --- | --- | --- | --- | --- | --- |\n")
                for row in differences:
                    old = f"{row['oldWidth']}×{row['oldHeight']}" if "oldWidth" in row else "—"
                    new = f"{row['newWidth']}×{row['newHeight']}" if "newWidth" in row else "—"
                    values = (row["id"], row["theme"], row["scene"], old, new, row["status"], row["reason"])
                    out.write("| " + " | ".join(map(cell, values)) + " |\n")
            out.write("\n")
    return dict(counts)
