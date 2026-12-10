# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Test static-glibc symlink creation, readlink/readlinkat and host output publication.

The C compiler (including static glibc) and Python are host-side test tools.
Example: python3 GlibcSymlink.py --cc /usr/bin/cc --uba /path/to/UbaCli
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
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--uba", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-glibc-symlink-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(args.cc.resolve()), "-DUBA_TEST_GLIBC_SYMLINK=1", "-static", "-O2", "-Wall", "-Wextra", "-Werror", "-o",
                    str(root / "probe"), str(Path(__file__).with_suffix(".c"))], check=True)
    elf = (root / "probe").read_bytes()
    if elf[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<H", elf, 18)[0] != 62:
        raise RuntimeError("Expected a Linux/amd64 ELF executable")
    phoff = struct.unpack_from("<Q", elf, 32)[0]
    phsize, phcount = struct.unpack_from("<HH", elf, 54)
    if any(struct.unpack_from("<I", elf, phoff + i * phsize)[0] == 3 for i in range(phcount)):
        raise RuntimeError("Probe must be statically linked")
    results = []
    for api, checks in (("symlink", 96), ("symlinkat", 132)):
        for mode in ("native", "local", "agent"):
            name = api + "-" + mode
            work = root / name
            work.mkdir()
            (work / "file").write_text("payload")
            (work / "dir").mkdir()
            (work / "alias").symlink_to("dir")
            (work / "dangling").symlink_to("missing")
            command = [str(root / "probe"), api, str(work)]
            if mode != "native":
                command = [str(args.uba.resolve()), f"-dir={root / ('store-' + name)}",
                           f"-workdir={work}", mode, *command]
            log_path = root / (name + ".log")
            with log_path.open("w") as log:
                proc = subprocess.run(command, cwd=work, stdout=log, stderr=subprocess.STDOUT, timeout=90)
            links = {"alias": "dir", "dangling": "missing", "relative": "file",
                     "absolute": str(work / "file"), "new-dangling": "missing",
                     "dir/parent": "../file", "long": "part/" * 120 + "missing"}
            if api == "symlinkat":
                links.update({"dir/dirfd": "../file", "absolute-path": "file"})
            publication_errors = []
            for path, target in links.items():
                if not (work / path).is_symlink() or os.readlink(work / path) != target:
                    publication_errors.append(path)
            if (work / "file").is_symlink() or (work / "file").read_text() != "payload":
                publication_errors.append("file")
            for path in ("new", "empty-target", "null-target"):
                if os.path.lexists(work / path):
                    publication_errors.append(path)
            passed = (proc.returncode == 0 and not publication_errors
                      and f"PASS static glibc {api}: {checks} checks" in log_path.read_text())
            results.append({"api": api, "mode": mode, "command": command, "exit": proc.returncode,
                            "publication_errors": publication_errors, "passed": passed})
            print(f"{'PASS' if passed else 'FAIL'} {name}: {log_path}", flush=True)
    (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
