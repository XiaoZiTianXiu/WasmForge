# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Verify static Go clone PIDFD ownership, exit signals and raw errors.

Requires a Linux amd64 host allowing user/PID/UTS namespaces, clone3/PIDFD, and Go with these stdlib
APIs (validated with Go 1.25.4). Go and Python are host-side test tools only.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--go", type=Path, required=True)
    parser.add_argument("--uba", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-go-clone-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GO111MODULE="off", CGO_ENABLED="0", GOOS="linux", GOARCH="amd64")
    subprocess.run([str(args.go.resolve()), "build", "-ldflags=-s -w -checklinkname=0",
                    "-o", str(root / "probe"), str(Path(__file__).with_suffix(".go"))], env=env, check=True)
    results = []
    scenarios = ["probe", "clone", "clone3", "errors"]
    scenarios += ["namespace-" + call + suffix for call in ("clone", "clone3")
                  for suffix in ("", "-temporary", "-parent-tid")]
    for scenario in scenarios:
        for mode in ("native", "local", "agent"):
            name = scenario + "-" + mode
            work = root / name
            work.mkdir()
            command = [str(root / "probe"), scenario]
            if mode != "native":
                command = [str(args.uba.resolve()), f"-dir={root / ('store-' + name)}",
                           f"-workdir={work}", mode, *command]
            log_path = root / (name + ".log")
            with log_path.open("w") as log:
                proc = subprocess.run(command, cwd=work, stdout=log, stderr=subprocess.STDOUT, timeout=90)
            passed = proc.returncode == 0 and f"PASS Go clone {scenario}" in log_path.read_text()
            results.append({"scenario": scenario, "mode": mode, "command": command,
                            "exit": proc.returncode, "passed": passed})
            (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
            print(f"{'PASS' if passed else 'FAIL'} {name}: {log_path}", flush=True)
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
