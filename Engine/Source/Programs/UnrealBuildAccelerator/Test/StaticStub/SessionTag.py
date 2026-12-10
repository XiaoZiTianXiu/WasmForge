# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Verify static Go session identity, parent-death signals and early-parent output.

Go and Python are host-side test tools, with no added worker prerequisites.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--go", type=Path, required=True)
    parser.add_argument("--uba", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-session-tag-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GO111MODULE="off", CGO_ENABLED="0", GOOS="linux", GOARCH="amd64")
    subprocess.run([str(args.go.resolve()), "build", "-ldflags=-s -w", "-o", str(root / "probe"),
                    str(Path(__file__).with_suffix(".go"))], env=env, check=True)
    results = []
    for scenario, mode in ((scenario, mode) for scenario in ("identity", "early-parent")
                           for mode in ("native", "local", "agent")):
        name = scenario + "-" + mode
        work = root / name
        work.mkdir()
        command = [str(root / "probe")]
        if scenario == "early-parent":
            command.append("early-parent")
        elif mode == "native":
            command.append("native")
        if mode != "native":
            command = [str(args.uba.resolve()), f"-dir={root / ('store-' + name)}",
                       f"-workdir={work}", mode, *command]
        log_path = root / (name + ".log")
        environment = dict(os.environ)
        environment.pop("UBA_SESSION_PROCESS", None)
        if mode == "native":
            environment["UBA_SESSION_PROCESS"] = "12345:fixture"
        with log_path.open("w") as log:
            proc = subprocess.run(command, cwd=work, env=environment,
                                  stdout=log, stderr=subprocess.STDOUT, timeout=90)
        if scenario == "identity":
            verified = "PASS static session tag and parent signal: 8 cases" in log_path.read_text()
        else:
            output = work / "late-child-output"
            deadline = time.monotonic() + 12
            verified = False
            while time.monotonic() < deadline:
                if output.exists() and output.read_bytes() == b"done":
                    verified = True
                    break
                time.sleep(0.05)
        passed = proc.returncode == 0 and verified
        results.append({"scenario": scenario, "mode": mode, "command": command, "exit": proc.returncode,
                        "verified": verified, "passed": passed})
        print(f"{'PASS' if passed else 'FAIL'} {name}: {log_path}", flush=True)
    (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
