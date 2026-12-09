"""The artifact verifier accepts arbitrary gallery inventories, not a snapshot list."""

import importlib.util
import csv
import json
from pathlib import Path
import struct
import tempfile
import unittest

from PIL import Image, ImageDraw

from ui_diff_sheet import make_sheet
import ui_gallery_pixels
from ui_gallery_sizes import write_size_report

spec = importlib.util.spec_from_file_location(
    "gallery_verifier", Path(__file__).with_name("verify-ui-gallery.py"))
verifier = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verifier)


class GalleryVerificationTests(unittest.TestCase):
    def make_gallery(self, root, groups):
        def png(path, width, height):
            path.parent.mkdir(parents=True, exist_ok=True)
            # The verifier reads the PNG signature and IHDR dimensions only.
            path.write_bytes(b"\x89PNG\r\n\x1a\n" + b"\0\0\0\rIHDR"
                             + struct.pack(">II", width, height))

        sections = []
        top = 64
        for module, captions in groups:
            images = []
            y = top + 76
            for row, caption in enumerate(captions):
                path = f"modules/{module}/sample-{row}.png"
                png(root / path, 320, 40)
                images.append({"caption": caption, "file": path,
                               "sourceSize": [320, 40], "captureMethod": "test-capture",
                               "imageRect": [64, y, 320, 40],
                               "captionRect": [64, y + 52, 320, 20], "row": row})
                y += 116
            path = f"modules/{module}/review.png"
            png(root / path, 448, y - top)
            sections.append({"id": module, "title": f"Title {module}", "file": path,
                             "headingRect": [64, top, 320, 52], "images": images})
            top = y + 64
        report = {"complete": True, "layout": "flow", "size": [448, top],
                  "theme": "light", "themeId": "lite-light", "sections": sections}
        png(root / "ui-review.png", *report["size"])
        (root / "ui-review.json").write_text(json.dumps(report), encoding="utf-8")

    def test_inventory_is_not_a_contract(self):
        variants = [
            [("new-module", ["Renamed panel"])],
            [("z-last", ["Empty is a valid descriptive word", "Added panel"]),
             ("a-first", ["Different panel"])],
            [("a-first", ["Different panel"]), ("z-last", ["Added panel"])],
        ]
        for groups in variants:
            with self.subTest(groups=groups), tempfile.TemporaryDirectory() as temporary:
                root = Path(temporary)
                self.make_gallery(root, groups)
                verifier.verify(root, "light")

    def test_missing_images_and_unpaired_reference_scenes_fail_verification(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            directory = root / "light"
            self.make_gallery(directory, [("workspace", ["Editing"])])
            reference = root / "reference/light"
            reference.mkdir(parents=True)
            original = {"file": "editing.png", "captureMethod": "test-capture"}
            catalog = {"theme": "light", "revision": "test-revision",
                       "modules": {"workspace": {"Editing": original}}}
            (reference / "catalog.json").write_text(json.dumps(catalog), encoding="utf-8")
            result = {"referenceRevision": "test-revision", "compared": [], "missing": {}, "added": []}
            (directory / "comparison.json").write_text(json.dumps(result), encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, "Editing"):
                verifier.verify(directory, "light", reference)

            dark = root / "reference/dark"
            dark.mkdir()
            for folder in (dark, reference):
                Image.new("RGB", (319, 40)).save(folder / "editing.png")
            numbered = {("linux", theme, "workspace", "Editing"): (number, original)
                        for theme, number in (("dark", "0001"), ("light", "0002"))}
            self.assertEqual(write_size_report(root, "linux", numbered, {"light"}),
                             {"missing": 1, "unexplained": 1})
            with (root / "size-review.csv").open(encoding="utf-8-sig", newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual([(r["id"], r["oldWidth"], r["newWidth"]) for r in rows],
                             [("0001", "319", ""), ("0002", "319", "320")])

            (directory / "modules/workspace/sample-0.png").unlink()
            with self.assertRaises(FileNotFoundError):
                verifier.verify(directory)

    def test_raw_galleries_can_be_paired_without_a_ci_catalog(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            reference, candidate = root / "reference", root / "candidate"
            for directory, method in ((reference, "qt-widget-client"), (candidate, "qt-quick-client")):
                self.make_gallery(directory, [("workspace", ["Editing"])])
                Image.new("RGB", (320, 40), "#181b21").save(
                    directory / "modules/workspace/sample-0.png")
                manifest = directory / "ui-review.json"
                report = json.loads(manifest.read_text(encoding="utf-8"))
                image = report["sections"][0]["images"][0]
                image.update(clientFile=f"clients/{image['file']}", clientCaptureMethod=method,
                             clientSize=[306, 36])
                client = directory / image["clientFile"]
                client.parent.mkdir(parents=True)
                Image.new("RGB", (306, 36), "#181b21").save(client)
                manifest.write_text(json.dumps(report), encoding="utf-8")
            output = root / "review"
            verifier.verify(candidate, compare_gallery=reference, pixel_review_dir=output)
            result = json.loads((output / "review.json").read_text(encoding="utf-8"))
            row, = result["compared"]
            self.assertEqual(row["status"], "identical")
            self.assertEqual((output / row["reference"]).resolve(),
                             (reference / "modules/workspace/sample-0.png").resolve())
            clients = json.loads((output / "clients/review.json").read_text(encoding="utf-8"))
            client, = clients["compared"]
            self.assertEqual(client["status"], "identical")
            self.assertEqual(client["size"], [306, 36])
            self.assertEqual((output / "clients" / client["reference"]).resolve(),
                             (reference / "clients/modules/workspace/sample-0.png").resolve())


class PixelReviewTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.before, self.after, self.output = (self.root / folder for folder in ("old", "new", "review"))
        self.before.mkdir()
        self.after.mkdir()
        self.originals = {}
        self.sections = {}

    def add_pair(self, caption, before, after, module="example",
                 original_method="qt-widget-content", candidate_method="qt-quick-window"):
        filename = f"{len(self.originals)}.png"
        before.save(self.before / filename)
        after.save(self.after / filename)
        self.originals[module, caption] = {"file": filename, "captureMethod": original_method}
        self.sections.setdefault(module, []).append(
            {"caption": caption, "file": filename, "captureMethod": candidate_method})

    def review(self):
        report = {"theme": "dark", "sections": [{"id": module, "images": images}
                                               for module, images in self.sections.items()]}
        return ui_gallery_pixels.review_pixels(self.after, report, self.before, self.originals,
                                               self.output)

    def test_review_locates_visible_regions_and_ignores_transparent_or_isolated_noise(self):
        before = Image.new("RGB", (260, 120), (56, 60, 72))
        after = before.copy()
        draw = ImageDraw.Draw(after)
        draw.rectangle((12, 23, 36, 38), fill=(62, 60, 72))
        draw.line((90, 50, 135, 95), fill=(56, 160, 72))
        draw.point((2, 2), fill="white")
        self.add_pair("Thin line and tint", before, after)

        self.add_pair("Transparent backdrop", Image.new("RGBA", (120, 80), (255, 0, 0, 0)),
                      Image.new("RGBA", (120, 80), (0, 0, 0, 0)))
        before = Image.new("RGB", (120, 80), (24, 27, 33))
        after = Image.new("RGB", before.size, (25, 26, 34))
        draw = ImageDraw.Draw(after)
        draw.point((2, 4), fill="white")
        draw.point((100, 40), fill="white")
        self.add_pair("Rounding and specks", before, after)

        rows = {row["caption"]: row for row in self.review()["compared"]}
        visible = rows["Thin line and tint"]
        self.assertEqual(visible["status"], "review")
        self.assertEqual([region["bounds"] for region in visible["regions"]],
                         [[12, 23, 25, 16], [90, 50, 46, 46]])
        self.assertTrue((self.output / visible["highlight"]).is_file())
        self.assertEqual(rows["Transparent backdrop"]["status"], "identical")
        self.assertEqual(rows["Rounding and specks"]["status"], "minor")

    def test_size_and_capture_changes_are_reported_without_fabricating_pixel_pairs(self):
        before = Image.new("RGB", (180, 100), "#181b21")
        self.add_pair("Dimensions", before, Image.new("RGB", (179, 101), "#181b21"))
        self.add_pair("Window decorated", before, before, original_method="qt-client-fallback",
                      candidate_method="x11-window-without-compositor")
        rows = {row["caption"]: row for row in self.review()["compared"]}
        self.assertEqual(rows["Dimensions"]["status"], "size-changed")
        self.assertEqual(rows["Dimensions"]["referenceSize"], [180, 100])
        self.assertEqual(rows["Dimensions"]["size"], [179, 101])
        self.assertEqual(rows["Window decorated"]["status"], "capture-changed")
        for row in rows.values():
            self.assertNotIn("differingPixels", row)

    def test_manual_sheet_groups_small_differences_and_measures_only_shared_pixels(self):
        old = Image.new("RGBA", (64, 40), (90, 60, 40, 255))
        new = Image.new("RGBA", (60, 44), (90, 60, 40, 255))
        old.putpixel((1, 1), (0, 0, 0, 0))
        new.putpixel((1, 1), (255, 255, 255, 0))
        new.putpixel((10, 20), (99, 60, 40, 255))
        new.putpixel((26, 20), (91, 60, 40, 255))
        new.putpixel((53, 20), (91, 60, 40, 255))
        old.save(self.before / "panel.png")
        new.save(self.after / "panel.png")
        sheet = self.output / "panel.png"
        metrics = make_sheet(self.before / "panel.png", self.after / "panel.png", sheet, 0)
        self.assertEqual((metrics["overlapPixels"], metrics["oldOnlyPixels"], metrics["newOnlyPixels"]),
                         (2400, 160, 240))
        self.assertEqual((metrics["changedPixels"], metrics["markedPixels"], metrics["maximumDelta"]),
                         (3, 3, 9))
        self.assertAlmostEqual(metrics["meanDelta"], 11 / 2400)
        self.assertAlmostEqual(metrics["rmsDelta"] ** 2, 83 / 2400)
        first, second = metrics["boxes"]
        self.assertLess(first[0], 10)
        self.assertLess(26, first[2])
        self.assertLess(first[2], second[0])
        self.assertLess(second[0], 53)
        self.assertLess(53, second[2])
        with Image.open(sheet) as image:
            image.verify()

    def test_dialog_background_regression_fails_with_original_evidence_after_capture_changes(self):
        before = Image.new("RGB", (300, 140), "#181b21")
        self.add_pair("About", before, before, module="01-workspace")
        changed = Image.new("RGB", (330, 170), "#181b21")
        ImageDraw.Draw(changed).rectangle((0, 30, 329, 155), fill="#f0f0f0")
        self.add_pair("Unsaved project confirmation", before, changed, module="01-workspace",
                      original_method="qt-client-fallback",
                      candidate_method="windows-desktop-window")

        with self.assertRaisesRegex(AssertionError, "Unsaved project confirmation dialog body"):
            self.review()
        result = json.loads((self.output / "review.json").read_text(encoding="utf-8"))
        row = next(row for row in result["compared"] if row["caption"].startswith("Unsaved"))
        self.assertEqual(row["status"], "size-changed")
        self.assertFalse(row["dialogBody"]["passed"])
        self.assertEqual(row["dialogBody"]["expectedColor"], "#181B21")
        self.assertTrue((self.output / row["candidate"]).is_file())
        self.assertTrue((self.output / "review.md").is_file())


if __name__ == "__main__":
    unittest.main()
