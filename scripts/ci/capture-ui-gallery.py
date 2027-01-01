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


def profile_editor_frames(gallery, log, env, cwd):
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


def vcpkg_install_dir(build):
    cache = {}
    for line in (build / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
        if "=" in line and not line.startswith(("//", "#")):
            key, value = line.split("=", 1)
            cache[key.split(":", 1)[0]] = value
    return Path(cache["VCPKG_INSTALLED_DIR"]) / cache["VCPKG_TARGET_TRIPLET"]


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
        installed = vcpkg_install_dir(build)
        env["PATH"] = os.pathsep.join(map(str, [qt / "bin", installed / "debug/bin",
                                               installed / "bin"])) + os.pathsep + env["PATH"]
    return env


def check_relocated_macos_app(app, build, qt, output):
    # The gallery needs SDK search paths. The packaged editor must start without them.
    with tempfile.TemporaryDirectory(prefix="relocated-editor-") as directory:
        root = Path(directory)
        bundle = app.parents[2]
        copy = root / bundle.name
        subprocess.run(["ditto", bundle, copy], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", copy], check=True)
        (root / "profile").mkdir()
        # dyld can write a single path in several chunks interleaved with application logs.
        trace = output / "relocated-dyld.log"
        trace.unlink(missing_ok=True)
        env = {k: os.environ[k] for k in ("HOME", "USER", "LANG", "TMPDIR") if k in os.environ}
        env.update(PATH="/usr/bin:/bin:/usr/sbin:/sbin", DYLD_PRINT_LIBRARIES="1",
                   DYLD_PRINT_TO_FILE=str(trace),
                   DSEL_TEST_DATA_ROOT=str(root / "profile"),
                   LITE_CHROME_CAPTURE=str(root / "capture"),
                   LITE_FORCE_NATIVE_FRAME="0", QT_FORCE_STDERR_LOGGING="1")
        log = output / "relocated-editor.log"
        run([copy / app.relative_to(bundle)], log, env, root, 180)
        if not any((root / "capture").rglob("*.png")):
            raise RuntimeError("Relocated editor did not capture its window")
        libraries = trace.read_text(errors="replace").splitlines()

        def loaded_from(path):
            prefixes = {str(path.absolute()) + "/", str(path.resolve()) + "/"}
            return next((line for line in libraries if any(p in line for p in prefixes)), None)

        if not loaded_from(copy / "Contents/Frameworks"):
            raise RuntimeError("No bundled frameworks in the relocated editor's dyld trace")
        for path in (qt, build, vcpkg_install_dir(build)):
            if line := loaded_from(path):
                raise RuntimeError(f"Relocated editor loaded a development library: {line}")


def capture(build, output, qt, *, profile_editors=False):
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
    report = {"platform": platform_id, "system": platform.platform(), "themes": [],
              "complete": False}
    if system == "Linux":
        report["desktop"] = "Xvfb with Openbox; no compositor or system shadows"
    manifest = root / "capture.json"
    verification_failures = []
    chrome_profile = tempfile.TemporaryDirectory(prefix="ui-gallery-chrome-")
    try:
        for theme in ("light", "dark"):
            directory = root / theme
            diagnostics = directory / "diagnostics"
            diagnostics.mkdir(parents=True, exist_ok=True)
            env = base_env | {
                "LITE_CAPTURE_THEME": theme,
                "DS_EDITOR_THEME": "lite",
                "DS_EDITOR_THEME_MODE": theme,
            }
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
                        env | {"LITE_UI_GALLERY": str(directory)}, binaries, 360)
                    if profile_editors and theme == "dark":
                        profile_env = env | {
                            "LITE_UI_GALLERY": str(directory),
                            "LITE_EDITOR_FRAME_PROFILE": str(directory / "editor-frame-profile.json"),
                            "LITE_EDITOR_PITCH_FRAME_PROFILE": str(directory / "pitch-frame-profile.json"),
                        }
                        profile_editor_frames(gallery, diagnostics / "editor-frames.log", profile_env,
                                              binaries)
                run([sys.executable, str(Path(__file__).with_name("verify-ui-gallery.py")),
                     str(directory), "--theme", theme],
                    diagnostics / "verify.log", env, binaries)
            except (subprocess.SubprocessError, OSError, RuntimeError) as error:
                print(f"{theme} gallery failed: {error}", flush=True)
                verification_failures.append(theme)
            else:
                print((diagnostics / "verify.log").read_text(encoding="utf-8"), flush=True)
                report["themes"].append(theme)
        if verification_failures:
            report["failedVerification"] = verification_failures
            raise RuntimeError(f"Gallery verification failed for {', '.join(verification_failures)}")
        if system == "Darwin":
            check_relocated_macos_app(app, build, qt, root)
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
                        help="Measure playback and navigation in the editor after dark theme capture")
    args = parser.parse_args()
    if not args.qt_dir:
        parser.error("--qt-dir or QT_ROOT_DIR is required")
    capture(args.build_dir.resolve(), args.output.resolve(), args.qt_dir.resolve(),
            profile_editors=args.profile_editors)
