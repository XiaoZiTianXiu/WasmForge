# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Build a static Go fixture on the host; test native, local and agent execution.

Example: python3 SymlinkFlags.py --go /path/to/go --uba /path/to/UbaCli
The worker needs only UbaAgent; Go and Python are host-side test tools.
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
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-symlink-flags-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GO111MODULE="off", CGO_ENABLED="0", GOOS="linux", GOARCH="amd64")
    subprocess.run([str(args.go.resolve()), "build", "-ldflags=-s -w", "-o", str(root / "probe"),
                    str(Path(__file__).with_suffix(".go"))], env=env, check=True)
    (root / "file").write_text("payload")
    (root / "dir").mkdir()
    (root / "dir/child").write_text("child")
    for name, target in (("link", "file"), ("chain", "link"), ("dangling", "missing"),
                         ("dirlink", "dir"), ("dir/ref", "../file")):
        (root / name).symlink_to(target)
    results = []
    for mode in ("native", "local", "agent"):
        command = [str(root / "probe")]
        if mode != "native":
            command = [str(args.uba.resolve()), f"-dir={root / ('store-' + mode)}",
                       f"-workdir={root}", mode, *command]
        log_path = root / (mode + ".log")
        with log_path.open("w") as log:
            proc = subprocess.run(command, cwd=root, stdout=log, stderr=subprocess.STDOUT, timeout=90)
        passed = proc.returncode == 0 and "PASS static symlink flags: 160 checks" in log_path.read_text()
        results.append({"mode": mode, "command": command, "exit": proc.returncode, "passed": passed})
        print(f"{'PASS' if passed else 'FAIL'} {mode}: {log_path}", flush=True)
    (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
