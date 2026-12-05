"""Preserve macOS crash reports from application and test processes."""

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess


def replay_unreported_crashes(build, results, reports):
    log = results / "ctest.log"
    if not log.is_file() or not shutil.which("lldb"):
        return
    crashed = set(re.findall(r"Test\s+#\d+:\s+(\w+)\s+\.+\*\*\*Exception:",
                             log.read_text(encoding="utf-8", errors="replace")))
    crashed = {name for name in crashed if not any(p.name.startswith(name + "-") for p in reports)}
    if not crashed:
        return
    test_list = subprocess.check_output(["ctest", "--test-dir", str(build), "--show-only=json-v1"])
    for test in json.loads(test_list)["tests"]:
        name = test["name"]
        if name not in crashed:
            continue
        properties = {p["name"]: p["value"] for p in test.get("properties", [])}
        command = ["cmake", "-E", "env", *properties.get("ENVIRONMENT", [])]
        for change in properties.get("ENVIRONMENT_MODIFICATION", []):
            command.extend(["--modify", change])
        command.extend(["--", "lldb", "--batch", "-o", "run", "-k", "thread backtrace all",
                        "--", *test["command"]])
        with (results / "crashes" / (name + "-lldb.txt")).open("w", encoding="utf-8") as trace:
            try:
                subprocess.run(command, cwd=properties.get("WORKING_DIRECTORY", build),
                               stdout=trace, stderr=subprocess.STDOUT,
                               timeout=float(properties.get("TIMEOUT", 300)) + 30)
            except (OSError, subprocess.TimeoutExpired) as error:
                print(error, file=trace)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results", type=Path, default=Path("build/test-results"))
    parser.add_argument("--build-dir", type=Path)
    args = parser.parse_args()
    results = args.results.resolve()
    output = results / "crashes"
    output.mkdir(parents=True, exist_ok=True)
    reports = Path.home() / "Library/Logs/DiagnosticReports"
    for report in reports.glob("*"):
        if (report.suffix in (".ips", ".crash")
                and report.name.startswith(("Test", "DsEditorLite", "DsConnectorLite"))):
            shutil.copy2(report, output / report.name)
            print(f"Preserved crash report: {report.name}")
    if args.build_dir:
        replay_unreported_crashes(args.build_dir.resolve(), results, list(output.glob("*.ips")) +
                                  list(output.glob("*.crash")))


if __name__ == "__main__":
    main()
