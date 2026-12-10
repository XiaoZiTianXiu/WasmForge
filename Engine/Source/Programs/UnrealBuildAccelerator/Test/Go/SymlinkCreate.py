# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Test preload Go symlink creation, stat errors, readlink, and host output publication with Go and UbaCli.

Builds an unstripped, dynamically linked Linux/amd64 probe.
Go and Python are host-side test tools, with no added worker prerequisites.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--go", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="Host C compiler for external linking")
    parser.add_argument("--uba", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-go-symlink-create-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GO111MODULE="off", CGO_ENABLED="1", CC=str(args.cc.resolve()), GOOS="linux", GOARCH="amd64")
    subprocess.run([str(args.go.resolve()), "build", "-ldflags=-linkmode=external", "-o", str(root / "probe"),
                    str(Path(__file__).with_suffix(".go"))], env=env, check=True)
    # Require PT_INTERP: a static executable would exercise a different dispatcher.
    elf = (root / "probe").read_bytes()
    if elf[:6] != b"\x7fELF\x02\x01":
        raise RuntimeError("Expected a Linux/amd64 ELF executable")
    phoff = struct.unpack_from("<Q", elf, 32)[0]
    phsize, phcount = struct.unpack_from("<HH", elf, 54)
    if not any(struct.unpack_from("<I", elf, phoff + i * phsize)[0] == 3 for i in range(phcount)):
        raise RuntimeError("Probe must be dynamically linked to test LD_PRELOAD")
    results = []
    for mode in ("native", "local", "agent"):
        work = root / mode
        work.mkdir()
        (work / "file").write_text("payload")
        (work / "dir").mkdir()
        (work / "alias").symlink_to("dir")
        (work / "dangling").symlink_to("missing")
        command = [str(root / "probe")]
        if mode != "native":
            command = [str(args.uba.resolve()), f"-dir={root / ('store-' + mode)}",
                       f"-workdir={work}", mode, *command]
        log_path = root / (mode + ".log")
        with log_path.open("w") as log:
            proc = subprocess.run(command, cwd=work, stdout=log, stderr=subprocess.STDOUT, timeout=90)
        outputs = {"file": "payload"}
        links = {"alias": "dir", "dangling": "missing"}
        for trap in (88, 266):
            prefix = f"s{trap}-"
            links.update({prefix + "relative": "file", prefix + "absolute": str(work / "file"),
                          prefix + "dangling": "missing", "dir/" + prefix + "parent": "../file",
                          prefix + "long": "part/" * 120 + "missing"})
        links.update({"dir/s266-dirfd": "../file", "s266-absolute-path": "file"})
        publication_errors = []
        for name, target in links.items():
            path = work / name
            if not path.is_symlink() or os.readlink(path) != target:
                publication_errors.append(name)
        for name, content in outputs.items():
            if (work / name).is_symlink() or (work / name).read_text() != content:
                publication_errors.append(name)
        for name in ("new", "s88-empty-target", "s266-empty-target", "s88-null-target", "s266-null-target"):
            if os.path.lexists(work / name):
                publication_errors.append(name)
        passed = (proc.returncode == 0 and "PASS preload Go symlink creation: 316 checks" in log_path.read_text()
                  and not publication_errors)
        results.append({"mode": mode, "command": command, "exit": proc.returncode,
                        "publication_errors": publication_errors, "passed": passed})
        print(f"{'PASS' if passed else 'FAIL'} {mode}: {log_path}", flush=True)
    (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
