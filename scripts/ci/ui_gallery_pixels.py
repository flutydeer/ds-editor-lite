"""Pixel comparison helpers for the standalone UI review tool."""

from dataclasses import dataclass
import os
from pathlib import Path
import re

from PIL import ImageChops


CONTENT_CAPTURE_PAIRS = {
    frozenset(("qt-widget-content", "qt-quick-window")),
    frozenset(("qt-widget-client", "qt-quick-client")),
}
CHANGED_RUN = re.compile(rb"[\x01-\xff]+")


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


@dataclass(eq=False)
class Region:
    left: int
    top: int
    right: int
    bottom: int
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
        other.parent = self

def connected_regions(delta):
    """Yield the bounding boxes of eight-connected regions in a binary mask."""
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
            region = Region(left, y, right, y + 1)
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


def pixel_delta(before, after):
    # Compare visible color and alpha without counting the hidden RGB of transparent pixels.
    assert before.size == after.size
    channels = [ImageChops.difference(a, b)
                for a, b in zip(before.convert("RGBa").split(), after.convert("RGBa").split())]
    maximum = channels[0]
    for channel in channels[1:]:
        maximum = ImageChops.lighter(maximum, channel)
    return maximum


def report_path(path, output):
    try:
        return Path(os.path.relpath(path, output)).as_posix()
    except ValueError:
        return path.resolve().as_posix()
