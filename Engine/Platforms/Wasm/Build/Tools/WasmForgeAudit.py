#!/usr/bin/env python3
"""
WasmForge Open-Source Release & Clean-Room Hygiene Audit Script.

Verifies:
1. Git history contains zero unauthorized legacy upstream author commits.
2. Required UE 5.9 EULA & independent fork notices exist and contain mandatory disclosures.
3. WasmForge-modified/added files contain zero personal machine paths, business project leaks,
   or legacy third-party fork references.
4. No accidental binary/proprietary static library artifacts (.a/.lib/.exe/.dll/.pdb) are tracked in WasmForge commits.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[5]

FORBIDDEN_AUTHORS = ("SteveSantoso", "PooyaEimandar")
FORBIDDEN_TOKENS = (
    "D:\\HTML5Local",
    "D:/HTML5Local",
    "D:\\项目\\HTML5",
    "D:/项目/HTML5",
    "XZHQ_Twin",
    "CesiumSandbox",
    "SteveSantoso",
    "PooyaEimandar",
    "PooyaEimandar/sib",
)
FORBIDDEN_EXTS = {".a", ".lib", ".dll", ".exe", ".pdb", ".so", ".dylib"}


def run_git(*args: str) -> str:
    res = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=True, check=True)
    return res.stdout


def main() -> int:
    failures: list[str] = []

    # 1. Check git commit history for forbidden authors.
    for author in FORBIDDEN_AUTHORS:
        out = run_git("log", "--all", f"--author={author}", "--oneline").strip()
        if out:
            failures.append(f"Found forbidden author commits for {author}:\n{out}")

    # 2. Check mandatory UE 5.9 EULA and independent fork files.
    license_md = ROOT / "LICENSE.md"
    if not license_md.is_file() or "December 10, 2026" not in license_md.read_text(encoding="utf-8", errors="replace"):
        failures.append("Missing UE 5.9 (December 10, 2026) LICENSE.md at repository root.")

    for doc_rel in ("README.md", "FORK_NOTICES.md", "Engine/Source/Editor/UnrealEd/Private/AboutScreen.cpp"):
        p = ROOT / doc_rel
        if not p.is_file():
            failures.append(f"Missing required fork notice file: {doc_rel}")
            continue
        text = p.read_text(encoding="utf-8", errors="replace")
        if "independently maintained modified fork of Unreal Engine" not in text:
            failures.append(f"Missing mandatory EULA fork disclosure phrase in {doc_rel}")

    # 3. Inspect all files added or modified since the base 5.9.0-release commit.
    base_commit = run_git("rev-list", "--max-parents=0", "HEAD").strip().splitlines()[0]
    changed_files = [
        line.strip()
        for line in run_git("diff", "--name-only", f"{base_commit}..HEAD").splitlines()
        if line.strip()
    ]
    untracked = [
        line.strip()
        for line in run_git("ls-files", "--others", "--exclude-standard").splitlines()
        if line.strip()
    ]
    all_touched = sorted(set(changed_files + untracked))
    self_rel = Path(__file__).resolve().relative_to(ROOT).as_posix()

    for rel in all_touched:
        if rel == self_rel:
            continue
        # Skip Epic's GitDependencies extracted untracked folders if any.
        if rel.startswith("Engine/Extras/AgentTools/"):
            continue
        path = ROOT / rel
        if not path.is_file():
            continue
        if path.suffix.lower() in FORBIDDEN_EXTS:
            failures.append(f"Forbidden binary artifact in WasmForge delta: {rel}")
            continue
        try:
            content = path.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        for token in FORBIDDEN_TOKENS:
            if token in content:
                failures.append(f"Forbidden token {token!r} found in {rel}")

    if failures:
        print("WasmForge Audit FAILED:")
        for item in failures:
            print("  -", item)
        return 1

    print(f"WasmForge Audit PASSED ({len(all_touched)} touched files scanned, 0 violations).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
