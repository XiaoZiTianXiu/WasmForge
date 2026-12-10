"""Check the Wasm kit's files against kit-manifest.sha1 and KIT.md, with the same result on Windows, Mac and Linux.

Usage: python Engine/Platforms/Wasm/Build/CheckKit.py [--root <Engine/Platforms/Wasm>] [--manifest <file>] [--kit-md <file>]
                                                      [--no-kit-md] [--write] [--add <path> ... --text | --binary]
The manifest is sha1sum's format. A row whose path follows `*` (binary mode) is a binary file: its sha1 is of the raw bytes.
A row whose path follows a space (text mode) is a text file: its sha1 is of the content with CRLF line endings converted to
LF, the depot's form, which a Mac or Linux workspace gets as it is and a Windows workspace gets with CRLF. So on Mac and Linux
`sha1sum -c kit-manifest.sha1` (Mac: `shasum -a 1 -c kit-manifest.sha1`) gives the same result as this script; on Windows
only this script does. The manifest itself may have either line ending. KIT.md's Files table must list every row with the
same sha1 and, in Bytes, the size under the same rule (text files: the LF size).
--write rewrites the sha1s of the manifest's rows and the sha1 and Bytes of KIT.md's rows from the files (rows are not
removed; each file keeps its line ending), then checks. --add <path> (under the root; implies --write) first adds a row for a
file the manifest does not list yet, to the manifest and to the end of KIT.md's table (fill in its What and Licence there):
--text for a p4 text file (two spaces), --binary for any other (`*`). Exit code 0 when every row matches, 1 otherwise.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent  # Engine/Platforms/Wasm

ROW = re.compile(r"^([0-9a-fA-F]{40}) ([ *])(.+)$")
KIT_ROW = re.compile(r"^\| `([^`]+)` \| ([0-9,]+) \| `([0-9a-fA-F]{40})` \|")
# any line that starts like a Files row must match KIT_ROW, so a malformed row is reported instead of skipped
KIT_ROW_START = re.compile(r"^\| `[^`]+` \| ")
# --add takes only names both formats hold as they are (no spaces, newlines, backticks or table bars)
SAFE_NAME = re.compile(r"^[A-Za-z0-9_.+-]+(/[A-Za-z0-9_.+-]+)*$")


def read_manifest(path: Path) -> list[tuple[str, bool, str]]:
    """(sha1, is_text, path) per row; blank lines are skipped. A line that is not a row, a path listed twice or a manifest
    with no rows is an error."""
    rows = []
    seen = set()
    for number, line in enumerate(path.read_bytes().decode("utf-8").splitlines(), 1):
        if not line.strip():
            continue
        match = ROW.match(line.rstrip())
        if not match:
            raise SystemExit(f"{path}:{number}: not a sha1sum row: {line!r}")
        if match.group(3) in seen:
            raise SystemExit(f"{path}:{number}: {match.group(3)} is listed twice")
        seen.add(match.group(3))
        rows.append((match.group(1).lower(), match.group(2) == " ", match.group(3)))
    if not rows:
        raise SystemExit(f"{path}: no rows")
    return rows


def kit_name(root: Path, given: str) -> str:
    """--add's path, which must already be a manifest path: relative to the root, forward slashes, made only of letters,
    digits and . _ + -, with no empty, . or .. part, naming a regular file reached through no symlink."""
    parts = given.split("/")
    if not SAFE_NAME.fullmatch(given) or any(part in ("", ".", "..") for part in parts):
        raise SystemExit(f"--add {given}: give the path relative to the root, with / and only letters, digits and . _ + -")
    path = root
    for part in parts:
        if not path.is_dir() or part not in os.listdir(path):
            raise SystemExit(f"--add {given}: no {part} in {path} (letter case must match the file's)")
        path = path / part
        if path.is_symlink():
            raise SystemExit(f"--add {given}: {path} is a symlink; add the real path")
    if not path.is_file():
        raise SystemExit(f"--add {given}: not a file under {root}")
    if path.resolve() != root.resolve().joinpath(*parts):
        raise SystemExit(f"--add {given}: the file's real path is {path.resolve()} (letter case, a symlink or a junction); "
                         "give the path exactly as it is under the root")
    return given


def kit_content(path: Path, is_text: bool) -> bytes:
    data = path.read_bytes()
    return data.replace(b"\r\n", b"\n") if is_text else data


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", type=Path, default=ROOT, help="folder the manifest's paths are relative to")
    parser.add_argument("--manifest", type=Path, help="default: <root>/kit-manifest.sha1")
    parser.add_argument("--kit-md", type=Path, help="default: KIT.md beside the manifest")
    parser.add_argument("--no-kit-md", action="store_true", help="do not check KIT.md")
    parser.add_argument("--write", action="store_true", help="refresh the manifest's and KIT.md's sha1s and sizes first")
    parser.add_argument("--add", action="append", default=[], metavar="PATH",
                        help="add a row for this file (under the root) first; implies --write; needs --text or --binary")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--text", action="store_true", help="--add's files are p4 text files: rows with two spaces")
    kind.add_argument("--binary", action="store_true", help="--add's files are binary: rows with *")
    args = parser.parse_args(argv)
    if args.add and not (args.text or args.binary):
        parser.error("--add needs --text or --binary (the file's p4 type)")
    if args.add and args.no_kit_md:
        parser.error("--add also adds the file's KIT.md row, so it can't run with --no-kit-md")
    args.write = args.write or bool(args.add)
    manifest = args.manifest or args.root / "kit-manifest.sha1"
    kit_md = None if args.no_kit_md else (args.kit_md or manifest.parent / "KIT.md")

    rows = read_manifest(manifest)
    added = []
    own = {p.resolve() for p in (manifest, kit_md) if p}
    if args.add and any(p.is_symlink() or os.path.lexists(p.with_name(p.name + ".new")) for p in (manifest, kit_md)):
        raise SystemExit("--add: the manifest or KIT.md is a symlink, or a .new copy is left beside it; nothing was written")
    requested = []
    for given in args.add:
        name = kit_name(args.root, given)
        requested.append(name)
        target = (args.root / name).resolve()
        if target in own or any(target == p.with_name(p.name + ".new") for p in own):
            raise SystemExit(f"--add {given}: the manifest and KIT.md (and their .new copies) can't list themselves")
        if name not in {r[2] for r in rows}:
            rows.append(("0" * 40, args.text, name))
            added.append(name)
    actual = {}
    for _, is_text, name in rows:
        file = args.root / name
        if file.is_file():
            data = kit_content(file, is_text)
            actual[name] = (hashlib.sha1(data).hexdigest(), len(data))
    gone = [name for name in requested if name not in actual]
    if gone:
        raise SystemExit(f"--add: {', '.join(gone)} went away before it was read; nothing was written")

    if args.write:
        # both files are read before either is written, so a failed read leaves neither half-refreshed
        text = kit_md.read_bytes().decode("utf-8") if kit_md else None
        # the manifest keeps its own line ending (a Windows workspace has it with CRLF)
        manifest_newline = "\r\n" if b"\r\n" in manifest.read_bytes() else "\n"
        writes = [(manifest, "".join(
            f"{actual.get(name, (sha1,))[0]} {' ' if is_text else '*'}{name}{manifest_newline}"
            for sha1, is_text, name in rows).encode())]
        if kit_md:
            def refresh(line: str) -> str:
                match = KIT_ROW.match(line)
                if not match or match.group(1) not in actual:
                    return line
                sha1, size = actual[match.group(1)]
                return f"| `{match.group(1)}` | {size:,} | `{sha1}` |" + line[match.end():]
            newline = "\r\n" if "\r\n" in text else "\n"
            lines = text.splitlines()
            if args.add:
                listed_rows = [i for i, line in enumerate(lines) if KIT_ROW.match(line)]
                if not listed_rows:
                    raise SystemExit(f"{kit_md}: no Files rows, so --add can't place a row; nothing was written")
                # the Files table is the run of table lines around its rows; a row there whose first cell names the file, in
                # any spelling (backticks or not), counts, so a malformed row isn't doubled and other tables don't count
                start, end = listed_rows[0], listed_rows[-1]
                while start > 0 and lines[start - 1].lstrip().startswith("|"):
                    start -= 1
                while end + 1 < len(lines) and lines[end + 1].lstrip().startswith("|"):
                    end += 1
                already = {line.split("|")[1].strip().strip("`").strip() for line in lines[start:end + 1]
                           if line.count("|") >= 2}
                new_rows = [name for name in dict.fromkeys(requested) if name not in already]
                lines[listed_rows[-1] + 1:listed_rows[-1] + 1] = [
                    f"| `{name}` | 0 | `{'0' * 40}` | (what) | (licence) |" for name in new_rows]
                for name in new_rows:
                    print(f"KIT.md: added {name}: fill in its What and Licence, and the Files heading's count")
            writes.append((kit_md, newline.join(refresh(line) for line in lines).encode() + newline.encode()))
        # each file is written beside itself and then moved over it, so a failed write leaves both files as they were
        staged = []
        for path, _ in writes:
            # the write bits too: a privileged process passes os.access on a p4 read-only (0444) file
            if not os.access(path, os.W_OK) or not path.stat().st_mode & 0o222:
                raise SystemExit(f"{path} is read-only: open it for edit first (p4 edit)")
        for path, data in writes:
            temp = path.with_name(path.name + ".new")
            temp.write_bytes(data)
            staged.append((temp, path))
        for temp, path in staged:
            os.replace(temp, path)
        rows = read_manifest(manifest)

    failed = 0
    for sha1, is_text, name in rows:
        if name not in actual:
            print(f"{name}: MISSING")
            failed += 1
        elif actual[name][0] != sha1:
            print(f"{name}: FAILED ({'text, CRLF as LF' if is_text else 'binary'}: {actual[name][0]}, manifest {sha1})")
            failed += 1
        else:
            print(f"{name}: OK")
    print(f"{len(rows) - failed}/{len(rows)} manifest rows match ({sum(r[1] for r in rows)} text, "
          f"{sum(not r[1] for r in rows)} binary)")

    if kit_md:
        listed = {}
        problems = []
        for line in kit_md.read_bytes().decode("utf-8").splitlines():
            match = KIT_ROW.match(line)
            if not match and KIT_ROW_START.match(line):
                problems.append(f"KIT.md: not a Files row: {line[:80]!r}")
            if match:
                if match.group(1) in listed:
                    problems.append(f"KIT.md: {match.group(1)}: listed twice")
                listed[match.group(1)] = (match.group(3).lower(), int(match.group(2).replace(",", "")))
        problems += [f"KIT.md: {name}: not listed" for _, _, name in rows if name not in listed]
        problems += [f"KIT.md: {name}: listed, not in the manifest" for name in listed if name not in {r[2] for r in rows}]
        for sha1, _, name in rows:
            if name in listed and listed[name][0] != sha1:
                problems.append(f"KIT.md: {name}: sha1 {listed[name][0]}, manifest {sha1}")
            if name in listed and name in actual and listed[name][1] != actual[name][1]:
                problems.append(f"KIT.md: {name}: Bytes {listed[name][1]:,}, file {actual[name][1]:,}")
        for problem in problems:
            print(problem)
        print(f"KIT.md: {len(listed)} rows, {len(problems)} problems")
        failed += len(problems)

    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
