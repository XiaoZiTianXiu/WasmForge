"""Run fixtures for the web and native runners: fixtures.json beside this file, plus a project's own file.

  python fixtures.py [--fixtures <project file.json>] [--project <Name>] [--native]     (print the table, expanded)

A fixture is: args (UE switches with placeholders), stop_after_ready (s after the first READY marker: the run ends as
stopped), stop_after (s after the page load or launch, 0 = none), timeout (s), expect (what result_v1 requires: ready, boot,
smoke, map, markers, warmup_s, max_missing, allow_missing), frames (its frame numbers mean something), net (default network
profile), mem_every, opfs (extra OPFS paths to read back), page (extra run_page.py arguments), map (first UE token).
A project file has the same shape ({"fixtures": {...}, "switches": {...}}) and wins key by key.
"""

from __future__ import annotations

import argparse
import copy
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENGINE_FILE = HERE / "fixtures.json"
_PLACEHOLDER = re.compile(r"\{(harness|time_origin|frame_log|marker_log|exit_after_ready|result_file)(?::([\d.]+))?\}")


def load(project_file: str | Path | None = None) -> dict:
    data = json.loads(ENGINE_FILE.read_text(encoding="utf-8"))
    if project_file:
        extra = json.loads(Path(project_file).read_text(encoding="utf-8"))
        for section in ("switches", "saved"):
            data.setdefault(section, {}).update(extra.get(section) or {})
        for name, fixture in (extra.get("fixtures") or {}).items():
            merged = copy.deepcopy(data["fixtures"].get(name, {}))
            merged.update(fixture)
            data["fixtures"][name] = merged
        data["project_file"] = str(project_file)
    return data


def names(data: dict) -> list[str]:
    return sorted(data["fixtures"])


def expand(data: dict, name: str, frame_log: str, marker_log: str, result_file: str = "", time_origin_ms: int | None = None) -> dict:
    """The fixture with its placeholders replaced: frame_log and marker_log are the paths the process writes (OPFS paths on
    the web, files in the run folder natively); an empty path drops its switch. time_origin_ms: the run's origin in epoch ms
    (native: the launch); None drops -UERunTimeOrigin (the web page passes its own navigation start)."""
    if name not in data["fixtures"]:
        raise SystemExit(f"fixtures: no fixture {name!r} (have: {', '.join(names(data))})")
    fixture = copy.deepcopy(data["fixtures"][name])
    switches = data.get("switches") or {}

    def one(match: re.Match) -> str:
        key, value = match.group(1), match.group(2)
        template = switches.get(key, "")
        if not template:
            return ""
        if key == "frame_log":
            return template.replace("{path}", frame_log) if frame_log else ""
        if key == "marker_log":
            return template.replace("{path}", marker_log) if marker_log else ""
        if key == "result_file":
            return template.replace("{path}", result_file) if result_file else ""
        if key == "time_origin":
            return template.replace("{epoch_ms}", str(int(time_origin_ms))) if time_origin_ms is not None else ""
        if key == "exit_after_ready":
            return template.replace("{seconds}", value or "10")
        return template

    fixture["args"] = " ".join(_PLACEHOLDER.sub(one, fixture.get("args", "")).split())
    fixture.setdefault("expect", {})
    fixture.setdefault("timeout", 300)
    fixture.setdefault("frames", False)
    fixture.setdefault("stop_after_ready", 0)
    fixture.setdefault("stop_after", 0)
    return fixture


def saved_web(data: dict, project: str) -> str:
    return (data.get("saved") or {}).get("web", "/{project}/Saved/Web/").replace("{project}", project)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--fixtures", default=None)
    parser.add_argument("--project", default="UE59WebTest")
    parser.add_argument("--native", action="store_true")
    args = parser.parse_args(argv)
    data = load(args.fixtures)
    web = saved_web(data, args.project)
    for name in names(data):
        fixture = expand(data, name, "<run>/framelog.csv" if args.native else web + "framelog.csv",
                         "<run>/markers.txt" if args.native else web + "markers.txt")
        print(f"{name:7} {fixture.get('about', '')}\n        args: {fixture['args'] or '(none)'}\n"
              f"        stop_after_ready {fixture['stop_after_ready']} s, timeout {fixture['timeout']} s, expect {fixture['expect']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
