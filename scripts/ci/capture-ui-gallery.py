#!/usr/bin/env python3
"""Capture both UI themes on a dedicated CI desktop."""

import argparse
from contextlib import contextmanager, ExitStack
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile


KEYBOARD_REFERENCE_CLIENT_SIZE = {"windows": "944x640", "macos": "944x597", "linux": "1200x900"}


def run(command, log, env, cwd, timeout=300):
    print(f"Running {' '.join(map(str, command))}", flush=True)
    with log.open("w", encoding="utf-8") as stream:
        try:
            subprocess.run(command, cwd=cwd, env=env, stdout=stream,
                           stderr=subprocess.STDOUT, timeout=timeout, check=True)
        except (subprocess.SubprocessError, OSError):
            sys.stdout.buffer.write(log.read_bytes())
            sys.stdout.buffer.flush()
            raise


def capture_canvas_images(gallery, log, env, cwd):
    command = [str(gallery), "captureUiGallery", "-v2"]
    timeout = 180
    profile_count = sum(bool(env.get(key)) for key in
                        ("LITE_EDITOR_FRAME_PROFILE", "LITE_EDITOR_PITCH_FRAME_PROFILE"))
    if profile_count and "LITE_EDITOR_FRAME_PROFILE_REQUESTS" in env:
        requests = int(env["LITE_EDITOR_FRAME_PROFILE_REQUESTS"])
        if requests < 1:
            raise ValueError("LITE_EDITOR_FRAME_PROFILE_REQUESTS must be a positive integer")
        # Each workload measures playback and navigation at the same cadence.
        timeout = max(timeout, 60 + (requests + 48) * 128 * profile_count // 1000)
        env = env.copy()
        env.setdefault("QTEST_FUNCTION_TIMEOUT", str(timeout * 1000))
    try:
        run(command, log, env, cwd, timeout)
    except subprocess.CalledProcessError as failure:
        debugger = {
            "Linux": ["gdb", "--batch", "-nx", "-ex", "run", "-ex", "thread apply all bt",
                      "--args"],
            "Darwin": ["lldb", "--batch", "-o", "run", "-k", "thread backtrace all", "--"],
        }.get(platform.system())
        if failure.returncode < 0 and debugger and shutil.which(debugger[0]):
            # Keep the first capture and its exit status even if the crash is intermittent.
            with tempfile.TemporaryDirectory() as replay, log.with_suffix(".backtrace.log").open(
                    "w", encoding="utf-8") as trace:
                try:
                    subprocess.run(debugger + command, cwd=cwd, env=env | {"LITE_UI_GALLERY": replay},
                                   stdout=trace, stderr=subprocess.STDOUT, timeout=90)
                except (OSError, subprocess.TimeoutExpired) as error:
                    print(error, file=trace)
        raise


@contextmanager
def linux_desktop(theme, diagnostics, env):
    """Use native Openbox frames inside the workflow's disposable Xvfb server."""
    with tempfile.TemporaryDirectory(prefix="ui-desktop-") as temporary, ExitStack() as stack:
        config = Path(temporary) / "openbox.xml"
        decoration = "Onyx" if theme == "dark" else "Clearlooks"
        config.write_text(
            '<?xml version="1.0"?><openbox_config xmlns="http://openbox.org/3.4/rc">'
            f'<theme><name>{decoration}</name></theme>'
            '<focus><focusNew>yes</focusNew></focus>'
            '</openbox_config>', encoding="utf-8")
        processes = []
        try:
            for name, command in (
                ("openbox", ["openbox", "--config-file", str(config)]),
            ):
                log = stack.enter_context((diagnostics / f"{name}.log").open("w"))
                processes.append(subprocess.Popen(command, env=env, stdout=log,
                                                  stderr=subprocess.STDOUT))
                time.sleep(1)
                if processes[-1].poll() is not None:
                    raise RuntimeError(f"{name} could not start; see {diagnostics}")
            yield
        finally:
            for process in reversed(processes):
                process.terminate()
                try:
                    process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def runtime_environment(build, qt):
    env = os.environ.copy()
    env.pop("QT_QPA_PLATFORM_PLUGIN_PATH", None)
    env.pop("QT_STYLE_OVERRIDE", None)
    env["QT_PLUGIN_PATH"] = str(qt / "plugins")
    env["QT_FORCE_STDERR_LOGGING"] = "1"
    env["LITE_SCREENSHOT_DESKTOP_CAPTURE"] = "1"
    system = platform.system()
    env["QT_QPA_PLATFORM"] = {"Windows": "windows", "Darwin": "cocoa", "Linux": "xcb"}[system]
    if system == "Darwin":
        env["DYLD_FRAMEWORK_PATH"] = str(qt / "lib")
    elif system == "Windows":
        cache = {}
        for line in (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
            if "=" in line and not line.startswith(("//", "#")):
                key, value = line.split("=", 1)
                cache[key.split(":", 1)[0]] = value
        installed = Path(cache["VCPKG_INSTALLED_DIR"]) / cache["VCPKG_TARGET_TRIPLET"]
        env["PATH"] = os.pathsep.join(map(str, [qt / "bin", installed / "debug/bin",
                                               installed / "bin"])) + os.pathsep + env["PATH"]
    return env


def capture_reference_keyboards(gallery, directory, env, cwd, reference, client_size):
    canvases = directory / "editor-canvases"
    keyboard_reference = canvases / "keyboard-reference"
    shutil.copytree(reference, keyboard_reference, dirs_exist_ok=True)
    viewports = json.loads((canvases / "quick/viewports.json").read_text(encoding="utf-8"))
    capture_dpr = viewports["piano-keyboard"]["dpr"]
    scale = float(env.get("QT_SCALE_FACTOR") or "1") / capture_dpr
    keyboard_env = env | {
        "LITE_UI_GALLERY": str(canvases / "keyboard-comparison"),
        "LITE_CAPTURE_EDITOR_CANVASES": "keyboard-reference",
        "LITE_KEYBOARD_REFERENCE": str(keyboard_reference),
        "LITE_KEYBOARD_REFERENCE_CLIENT_SIZE": client_size,
        "QT_SCALE_FACTOR": str(scale),
    }
    capture_canvas_images(gallery, directory / "diagnostics/keyboards.log", keyboard_env, cwd)


def capture(build, output, qt, *, profile_editors=False, require_reference_sizes=False):
    from ui_gallery_sizes import numbered_references, write_size_report

    system = platform.system()
    platform_id = {"Windows": "windows", "Darwin": "macos", "Linux": "linux"}[system]
    root = output / platform_id
    root.mkdir(parents=True, exist_ok=True)
    binaries = build / "out/bin"
    app = binaries / ("DsEditorLite.exe" if system == "Windows" else "DsEditorLite")
    if system == "Darwin":
        app = binaries / "DsEditorLite.app/Contents/MacOS/DsEditorLite"
    gallery = binaries / ("TestApplicationGui.exe" if system == "Windows" else "TestApplicationGui")
    for binary in (app, gallery):
        if not binary.is_file():
            raise FileNotFoundError(binary)
    base_env = runtime_environment(build, qt)
    references = Path(__file__).resolve().parents[2] / "src/tests/TestApplicationGui/references"
    original = root / "reference"
    with zipfile.ZipFile(references / "workspace" / (platform_id + ".zip")) as archive:
        archive.extractall(original)
    report = {"platform": platform_id, "system": platform.platform(), "themes": [],
              "capturePolicy": "reference", "complete": False}
    if system == "Linux":
        report["desktop"] = "Xvfb with Openbox; no compositor or system shadows"
    manifest = root / "capture.json"
    verification_failures = []
    captured_themes = set()
    numbered = numbered_references(references / "workspace")
    chrome_profile = tempfile.TemporaryDirectory(prefix="ui-gallery-chrome-")
    try:
        for theme in ("light", "dark"):
            directory = root / theme
            diagnostics = directory / "diagnostics"
            diagnostics.mkdir(parents=True, exist_ok=True)
            env = base_env | {"LITE_CAPTURE_THEME": theme, "DS_EDITOR_THEME": f"lite-{theme}",
                              "LITE_UI_CAPTURE_PROFILE": str(original / theme / "catalog.json")}
            if profile_editors:
                env["LITE_CAPTURE_GALLERY_CLIENTS"] = "1"
            try:
                with ExitStack() as stack:
                    if system == "Linux":
                        stack.enter_context(linux_desktop(theme, diagnostics, env))
                    for mode in ("1", "0"):
                        capture_env = env | {"LITE_CHROME_CAPTURE": str(directory),
                                             "DSEL_TEST_DATA_ROOT": chrome_profile.name,
                                             "LITE_FORCE_NATIVE_FRAME": mode}
                        run([str(app)], diagnostics / f"main-{mode}.log", capture_env, binaries, 180)
                    run([str(gallery), "captureUiGallery", "-v1"],
                        diagnostics / "gallery.log",
                        env | {"LITE_UI_GALLERY": str(directory),
                               "LITE_UI_GALLERY_REFERENCE": str(original / theme)},
                        binaries, 360)
                    captured_themes.add(theme)
                    if profile_editors:
                        run([str(gallery), "captureUiGallery", "-v1"],
                            diagnostics / "transport.log",
                            env | {"LITE_UI_GALLERY": str(directory),
                                   "LITE_CAPTURE_TITLE_CONTROLS": "1",
                                   "LITE_TRANSPORT_REFERENCE": str(references / "transport" / theme)},
                            binaries, 180)
                        canvases = directory / "editor-canvases" / "quick"
                        canvas_env = env | {"LITE_UI_GALLERY": str(canvases),
                                            "LITE_CAPTURE_EDITOR_CANVASES": "quick"}
                        if theme == "dark":
                            canvas_env["LITE_EDITOR_FRAME_PROFILE"] = str(directory / "editor-frame-profile.json")
                            canvas_env["LITE_EDITOR_PITCH_FRAME_PROFILE"] = str(directory / "pitch-frame-profile.json")
                        capture_canvas_images(gallery, diagnostics / "canvases-quick.log", canvas_env,
                                              binaries)
                        capture_reference_keyboards(gallery, directory, env, binaries,
                                                    references / "keyboards" / platform_id / theme,
                                                    KEYBOARD_REFERENCE_CLIENT_SIZE[platform_id])
                run([sys.executable, str(Path(__file__).with_name("verify-ui-gallery.py")),
                     str(directory), "--theme", theme, "--reference", str(original / theme),
                     "--platform", platform_id, "--require-capture-match"],
                    diagnostics / "verify.log", env, binaries)
            except (subprocess.SubprocessError, OSError, RuntimeError) as error:
                print(f"{theme} gallery failed: {error}", flush=True)
                verification_failures.append(theme)
            else:
                print((diagnostics / "verify.log").read_text(encoding="utf-8"), flush=True)
                report["themes"].append(theme)
        sizes = write_size_report(root, platform_id, numbered, captured_themes,
                                  os.environ.get("GITHUB_STEP_SUMMARY"))
        report["sizeReview"] = sizes
        if verification_failures:
            report["failedVerification"] = verification_failures
            raise RuntimeError(f"Gallery verification failed for {', '.join(verification_failures)}")
        if require_reference_sizes and any(sizes.get(status) for status in
                                           ("unexplained", "missing", "unreadable")):
            raise RuntimeError(f"Unresolved gallery dimensions. See {root / 'size-review.csv'}")
        report["complete"] = True
    finally:
        manifest.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        chrome_profile.cleanup()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--qt-dir", type=Path, default=os.environ.get("QT_ROOT_DIR"))
    parser.add_argument("--profile-editors", action="store_true",
                        help="Capture focused control comparisons and editor frame workloads")
    parser.add_argument("--require-reference-sizes", action="store_true",
                        help="Fail after both themes if a reference PNG size difference is unexplained")
    args = parser.parse_args()
    if not args.qt_dir:
        parser.error("--qt-dir or QT_ROOT_DIR is required")
    capture(args.build_dir.resolve(), args.output.resolve(), args.qt_dir.resolve(),
            profile_editors=args.profile_editors, require_reference_sizes=args.require_reference_sizes)
