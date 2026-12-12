#!/usr/bin/env python3
"""Make annotated, native-resolution review sheets from two still images or two screenshot trees."""

import argparse
from collections import Counter
from html import escape
import json
from pathlib import Path
import re
from tempfile import TemporaryDirectory
from typing import NamedTuple
from urllib.parse import quote

from ui_diff_sheet import make_sheet, open_screenshot, percentage
from ui_gallery_pixels import report_path, scene_index


REPORT_FORMAT = "ui-diff-sheets-v1"
IMAGE_SUFFIXES = {".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tiff", ".tif", ".gif"}


class Scene(NamedTuple):
    platform: str
    theme: str
    module: str
    caption: str


class Shot(NamedTuple):
    path: Path
    method: str = ""


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def find_files(root, name, output):
    return sorted(path for path in root.rglob(name)
                  if not (output.is_relative_to(root) and path.is_relative_to(output)))


def inventory(root, output):
    manifests = (find_files(root, "ui-review.json", output)
                 or find_files(root, "catalog.json", output))
    shots = {}
    for path in manifests:
        data = read_json(path)
        if path.name == "catalog.json":
            platform = data.get("platform", "")
            entries = {(module, caption): item for module, images in data["modules"].items()
                       for caption, item in images.items()}
        else:
            capture = path.parent.parent / "capture.json"
            platform = read_json(capture)["platform"] if capture.is_file() else ""
            entries = scene_index(data)
        for (module, caption), item in entries.items():
            key = Scene(platform, data["theme"], module, caption)
            if key in shots:
                raise ValueError(f"Ambiguous scene {key} in {path}")
            image = (path.parent / item["file"]).resolve()
            if not image.is_relative_to(path.parent) or not image.is_file():
                raise ValueError(f"Invalid screenshot path in {path}: {item['file']}")
            shots[key] = Shot(image, item.get("captureMethod", ""))
    if not manifests:
        for path in find_files(root, "*", output):
            if (path.is_file() and path.suffix.lower() in IMAGE_SUFFIXES
                    and path.name.lower() not in {"ui-review.png", "review.png"}):
                rel = path.relative_to(root)
                shots[Scene("", "", rel.parent.as_posix(), rel.name)] = Shot(path)
    return shots, bool(manifests)


def pair_inventories(old_root, new_root, output):
    old, old_gallery = inventory(old_root, output)
    new, new_gallery = inventory(new_root, output)
    if old_gallery != new_gallery:
        def by_path(shots, root):
            return {Scene("", "", s.path.parent.relative_to(root).as_posix(), s.path.name): s
                    for s in shots.values()}
        return by_path(old, old_root), by_path(new, new_root)
    platforms = {key.platform for shots in (old, new) for key in shots if key.platform}
    if len(platforms) == 1:
        platform, = platforms

        def normalize(shots):
            result = {key._replace(platform=key.platform or platform): shot
                      for key, shot in shots.items()}
            if len(result) != len(shots):
                raise ValueError("Multiple galleries contain the same platform, theme and scene")
            return result
        return normalize(old), normalize(new)
    return old, new


def previous_sheets(output):
    manifest = output / "review.json"
    if not manifest.is_file():
        return set()
    report = read_json(manifest)
    if not isinstance(report, dict) or report.get("format") != REPORT_FORMAT:
        return set()
    return {row["file"] for row in report["scenes"]
            if re.fullmatch(r"sheets/\d+-[^/\\]+\.png", row["file"])}


def write_index(path, rows, threshold, labels):
    counts = Counter(row["status"] for row in rows)
    def ranking(row):
        metrics = row.get("metrics")
        return (not metrics, -metrics["changedPixels"] if metrics else 0,
                -metrics["maximumDelta"] if metrics else 0,
                row["platform"], row["theme"], row["module"], row["caption"])

    ranked = sorted(rows, key=ranking)
    groups = sorted({(row["platform"], row["theme"]) for row in rows})
    group_ids = {key: f"g{i}" for i, key in enumerate(groups)}
    page = ['<!doctype html><html lang="zh-CN"><meta charset="utf-8">',
            '<meta name="viewport" content="width=device-width,initial-scale=1">',
            '<title>UI 差异核验</title><style>',
            'body{font:16px/1.55 system-ui,sans-serif;color:#192839;margin:2rem auto;max-width:80rem;padding:0 1rem}'
            'table{border-collapse:collapse;width:100%;margin:0 0 2rem}td,th{text-align:left;padding:.4rem .65rem;'
            'border-bottom:1px solid #dce2e7}th{background:#edf2f5;position:sticky;top:0}a{color:#174c88}'
            'td:nth-last-child(-n+4){font-variant-numeric:tabular-nums}'
            'h2{margin:2rem 0 .5rem}p{color:#44566a}</style>',
            '<h1>UI 差异核验</h1>',
            f'<p>旧版　{escape(labels[0])}　　新版　{escape(labels[1])}</p>',
            f'<p>已配对 {counts["paired"]} 张　仅旧版 {counts["old-only"]} 张　仅新版 {counts["new-only"]} 张。'
            f'点击场景查看原尺寸三栏图。玫红矩形标出色差大于 {threshold} 的区域。'
            '右图采用统一的黑白对数色阶，色差越大越亮。斜线表示仅一侧有原图的范围。'
            '面积只统计重叠区内有色差的物理像素，每个像素计一次。最大色差取预乘 RGBA 通道差的最大值（0–255）。</p>',
            '<label>降序排列 <select id="sort"><option value="area">差异面积</option>'
            '<option value="peak">最大色差</option></select></label>　'
            '<label>平台与主题 <select id="group"><option value="">全部</option>']
    for key in groups:
        page.append(f'<option value="{group_ids[key]}">{escape(" / ".join(filter(None, key)) or "截图")}</option>')
    page.extend(['</select></label>　'
            '<label>最大色差 Δ 上限 <input id="limit" type="number" min="0" max="255" step="1" placeholder="不限"></label>　'
            '<label><input id="changed" type="checkbox">只看有差异的场景</label>　'
            '<output id="matches" aria-live="polite"></output>',
            '<table><thead><tr><th>平台与主题</th><th>模块</th><th>场景</th>'
            '<th>几何与采集</th><th>差异面积（px）</th><th>占比</th><th>平均色差</th><th>最大色差</th>'
            '</tr></thead><tbody>'])
    for row in ranked:
        metrics = row.get("metrics")
        count, peak, changed = "", "", True
        if metrics:
            notes = []
            if metrics["oldSize"] != metrics["newSize"]:
                old_w, old_h = metrics["oldSize"]
                new_w, new_h = metrics["newSize"]
                notes.append(f'{old_w}×{old_h} → {new_w}×{new_h}')
                notes.append(f'仅旧 {metrics["oldOnlyPixels"]:,} px，仅新 {metrics["newOnlyPixels"]:,} px')
            if metrics["captureScopeChanged"]:
                notes.append("采集范围待核")
            count, peak = metrics["changedPixels"], metrics["maximumDelta"]
            changed = bool(count or metrics["oldSize"] != metrics["newSize"])
            cells = (f'<td>{"<br>".join(notes) or "—"}</td><td>{count:,}</td>'
                     f'<td>{escape(percentage(count, metrics["overlapPixels"]))}</td>'
                     f'<td>{metrics["meanDelta"]:.3f}</td><td>{peak}</td>')
        else:
            side = "仅旧版" if row["status"] == "old-only" else "仅新版"
            cells = f'<td colspan="5">{side}</td>'
        key = (row["platform"], row["theme"])
        url = escape(quote(row["file"]))
        page.append(f'<tr data-area="{count}" data-peak="{peak}" data-changed="{int(changed)}" '
                    f'data-group="{group_ids[key]}"><td>{escape(" / ".join(filter(None, key)))}</td>'
                    f'<td>{escape(row["module"])}</td><td><a href="{url}">{escape(row["caption"])}</a>'
                    f'</td>{cells}</tr>')
    page.append('</tbody></table>')
    page.append('''<script>
const limit = document.getElementById("limit");
const changed = document.getElementById("changed");
const group = document.getElementById("group");
const sort = document.getElementById("sort");
const body = document.querySelector("tbody");
const rows = [...body.rows];
function filterScenes() {
    const maximum = limit.valueAsNumber;
    let visible = 0;
    for (const row of rows) {
        const aboveLimit = Number.isFinite(maximum) &&
            (row.dataset.peak === "" || Number(row.dataset.peak) > maximum);
        row.hidden = aboveLimit || (changed.checked && row.dataset.changed === "0") ||
            (group.value !== "" && row.dataset.group !== group.value);
        if (!row.hidden) visible++;
    }
    document.getElementById("matches").textContent = visible + " 个场景";
}
function orderScenes() {
    const metric = sort.value;
    const secondary = metric === "peak" ? "area" : "peak";
    const value = (row, key) => row.dataset[key] === "" ? -1 : Number(row.dataset[key]);
    body.append(...rows.slice().sort((a, b) => value(b, metric) - value(a, metric) ||
                                             value(b, secondary) - value(a, secondary)));
}
if ([...group.options].some(option => option.value === location.hash.slice(1)))
    group.value = location.hash.slice(1);
group.addEventListener("change", filterScenes);
sort.addEventListener("change", orderScenes);
limit.addEventListener("input", filterScenes);
changed.addEventListener("change", filterScenes);
filterScenes();
</script>''')
    path.write_text('\n'.join(page) + '\n</html>\n', encoding="utf-8")


def batch(old_root, new_root, output, threshold, labels):
    if output in (old_root, new_root):
        raise ValueError("Use a separate output directory for the report")
    old, new = pair_inventories(old_root, new_root, output)
    if not old and not new:
        raise ValueError("No individual screenshots found in either input directory")
    output.mkdir(parents=True, exist_ok=True)
    sheet_dir = output / "sheets"
    if sheet_dir.resolve() != sheet_dir or any(shot.path.is_relative_to(sheet_dir)
                                               for shots in (old, new) for shot in shots.values()):
        raise ValueError(f"The output sheets directory would overwrite inputs or a linked directory: {sheet_dir}")
    previous = previous_sheets(output)
    rows = []
    with TemporaryDirectory(dir=output, prefix=".ui-diff-") as temporary:
        stage = Path(temporary)
        (stage / "sheets").mkdir()
        for i, key in enumerate(sorted(old.keys() | new.keys()), 1):
            before, after = old.get(key), new.get(key)
            name = f"{i:04d}-{(after or before).path.stem[:80]}.png"
            destination = Path("sheets") / name
            row = dict(key._asdict(), file=destination.as_posix())
            for side, shot in (("old", before), ("new", after)):
                if shot:
                    row[side] = {"source": report_path(shot.path, output), "captureMethod": shot.method}
            if before and after:
                row["status"] = "paired"
                title = " / ".join(filter(None, (key.platform, key.theme, key.caption)))
                row["metrics"] = make_sheet(before.path, after.path, stage / destination, threshold,
                                            title=title, labels=labels, old_method=before.method,
                                            new_method=after.method)
            else:
                row["status"] = "old-only" if before else "new-only"
                open_screenshot((before or after).path).save(stage / destination)
            rows.append(row)
        write_index(stage / "index.html", rows, threshold, labels)
        report = {"format": REPORT_FORMAT, "oldLabel": labels[0], "newLabel": labels[1],
                  "colorScale": "log1p-grayscale", "threshold": threshold, "scenes": rows}
        (stage / "review.json").write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n",
                                           encoding="utf-8")
        sheet_dir.mkdir(exist_ok=True)
        for row in rows:
            (stage / row["file"]).replace(output / row["file"])
        (stage / "review.json").replace(output / "review.json")
        (stage / "index.html").replace(output / "index.html")
        for stale in previous - {row["file"] for row in rows}:
            (output / stale).unlink(missing_ok=True)
    counts = Counter(row["status"] for row in rows)
    print(f'{counts["paired"]} pairs, {counts["old-only"]} old only, {counts["new-only"]} new only. '
          f'{output / "index.html"}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("old", type=Path, help="Old screenshot, gallery or directory of individual images")
    parser.add_argument("new", type=Path, help="New screenshot, gallery or directory of individual images")
    parser.add_argument("-o", "--output", type=Path, required=True,
                        help="Output PNG for a pair, directory for a batch")
    parser.add_argument("--old-label", help="Old version shown on the sheets (default: input name)")
    parser.add_argument("--new-label", help="New version shown on the sheets (default: input name)")
    parser.add_argument("--threshold", type=int, default=0, metavar="0..255",
                        help="Box pixels above this channel delta. Metrics and heatmap include all pixels.")
    args = parser.parse_args()
    old, new, output = (path.resolve() for path in (args.old, args.new, args.output))
    labels = (args.old_label or old.name, args.new_label or new.name)
    if not 0 <= args.threshold <= 255:
        parser.error("--threshold must be in 0..255")
    try:
        if old.is_dir() and new.is_dir():
            batch(old, new, output, args.threshold, labels)
        elif old.is_file() and new.is_file():
            if output in (old, new) or output.suffix.lower() != ".png":
                parser.error("Specify a separate .png output for a pair")
            output.parent.mkdir(parents=True, exist_ok=True)
            with TemporaryDirectory(dir=output.parent) as temporary:
                rendered = Path(temporary) / "sheet.png"
                metrics = make_sheet(old, new, rendered, args.threshold, labels=labels)
                rendered.replace(output)
            print(f'{metrics["changedPixels"]:,} / {metrics["overlapPixels"]:,} pixels changed. {output}')
        else:
            parser.error("Supply two existing image files or two existing directories")
    except (OSError, ValueError, KeyError, AssertionError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
