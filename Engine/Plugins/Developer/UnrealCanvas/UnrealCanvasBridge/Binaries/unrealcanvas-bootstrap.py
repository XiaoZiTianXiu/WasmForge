#!/usr/bin/env python3
"""Extract a released server zip into the user's Unreal Canvas builds folder.

Stage one of the Unreal Canvas install. Verifies the payload digest, extracts to a
temporary sibling, then atomically renames it into place so a partial extract is
never discoverable as a valid build. Stdlib only: this runs under the engine's
bundled Python 3.11 with no site-packages.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import sys
import tempfile
import time
import zipfile
from datetime import datetime, timezone
from pathlib import Path

EXIT_OK = 0
EXIT_DIGEST_MISMATCH = 2
EXIT_ZIP_MISSING = 3
EXIT_EXTRACT_FAILED = 4
EXIT_RENAME_FAILED = 5
EXIT_USAGE = 64

_CHUNK = 1 << 20

# Written into every build directory this script creates, before the atomic
# rename, so it lands with the rest of the payload and a build is never
# observable without it. Its presence — not its content — is what makes a
# folder a prune candidate; see MARKER guard in prune().
MARKER_NAME = ".unrealcanvas-installed"


class _BootstrapParser(argparse.ArgumentParser):
    """argparse exits 2 on a usage error, which the CLI contract assigns to a
    digest mismatch. A caller's quoting bug must not read as a corrupt download."""

    def error(self, message: str) -> None:  # type: ignore[override]
        self.print_usage(sys.stderr)
        print(f"error: {message}", file=sys.stderr)
        raise SystemExit(EXIT_USAGE)


def progress(pct: int, message: str) -> None:
    """Emit a progress line the plugin's stdout parser understands."""
    print(f"[UNREALCANVAS-INSTALL] progress {pct} {message}", flush=True)


def verify_digest(zip_path: Path, expected_sha256: str) -> bool:
    """True when zip_path hashes to expected_sha256 (case-insensitive hex)."""
    digest = hashlib.sha256()
    with open(zip_path, "rb") as handle:
        for chunk in iter(lambda: handle.read(_CHUNK), b""):
            digest.update(chunk)
    return digest.hexdigest().lower() == expected_sha256.strip().lower()


def expected_builds_root() -> Path:
    """The only builds root the calling C++ plugin ever passes as --dest's
    parent: Unreal's FPlatformProcess::UserSettingsDir() plus the shared builds
    subfolder below.

    This deliberately duplicates the engine's path expression rather than
    depending on it — a standalone stdlib script has no supported way to call
    into the engine anyway. The duplication is acceptable precisely because a
    mismatch (this drifting from the engine's real definition, or the caller
    pointing --dest somewhere else entirely) degrades prune() to "don't
    delete anything," never to "delete the wrong thing."
    """
    if os.name == "nt":
        local_app_data = os.environ.get("LOCALAPPDATA")
        base = Path(local_app_data) if local_app_data else Path.home() / "AppData" / "Local"
        return base / "UnrealCanvas" / "Builds"
    if sys.platform == "darwin":
        # "Epic" is not optional here. FApplePlatformProcess::UserSettingsDir()
        # delegates to ApplicationSettingsDir(), which appends "/Epic/" to the
        # Application Support folder, exactly as the Unix branch below appends
        # "/.config/Epic/". Omitting it made this guard unmatchable on macOS, so
        # prune() no-opped on the whole platform and builds accumulated forever.
        # (Windows is the odd one out legitimately: UserSettingsDir() there is bare
        # LocalAppData with no "Epic" component.)
        return Path.home() / "Library" / "Application Support" / "Epic" / "UnrealCanvas" / "Builds"
    return Path.home() / ".config" / "Epic" / "UnrealCanvas" / "Builds"


# What the plugin's version discovery actually looks for, which is the only thing
# that makes an existing folder count as "already installed". This must stay in step
# with GetServerExecutableName() on the C++ side: accepting a name discovery then
# ignores reports success for a folder that will never be found, which is the silent
# install loop the dest checks below exist to prevent.
SERVER_BINARY_NAMES = ("unrealcanvas-server.exe",) if os.name == "nt" else ("unrealcanvas-server",)

# Orphaned staging trees older than this are reclaimable. The caller holds a
# cross-editor lock for the whole run, so anything here is already dead — but a
# hand-run of this script holds no lock, so an age floor keeps that case from
# deleting a concurrent install's staging directory.
STAGING_REAP_AGE_SECONDS = 3600


def _has_server_binary(build_dir: Path) -> bool:
    """True when `build_dir` holds the server binary this platform's discovery requires.

    See SERVER_BINARY_NAMES: the accepted name is platform-specific precisely so this
    agrees with what the plugin will actually discover, rather than with what happens
    to be on disk.
    """
    for name in SERVER_BINARY_NAMES:
        try:
            if (build_dir / name).is_file():
                return True
        except OSError:
            continue
    return False


def _reap_orphaned_staging(builds_root: Path) -> None:
    """Remove '.tmp-*' staging trees left by a killed interpreter.

    The plugin hard-kills the bootstrap (TerminateProc) when the module unloads
    mid-install, so none of this script's cleanup paths run and a partially
    extracted staging tree is orphaned. prune() deliberately skips the '.tmp-*'
    prefix so it never touches a live extraction, which means nothing else ever
    reclaims these — they accumulate across every interrupted install.

    Best-effort throughout: this runs before an install that is about to succeed,
    and must never be the reason one fails.
    """
    now = time.time()
    try:
        entries = list(builds_root.iterdir())
    except OSError:
        return

    for path in entries:
        if not path.name.startswith(".tmp-"):
            continue
        try:
            if not path.is_dir() or now - path.stat().st_mtime < STAGING_REAP_AGE_SECONDS:
                continue
            shutil.rmtree(path)
            print(f"warning: reclaimed orphaned staging directory {path}", file=sys.stderr)
        except OSError as err:
            print(f"warning: could not reclaim {path}: {err}", file=sys.stderr)


def _write_marker(build_dir: Path, version: str) -> None:
    """Mark `build_dir` as a build this script created.

    Written before the atomic rename (into the staging directory) so it lands
    with the rest of the payload — a build is never visible under its final
    name without this file already present. Content is for a human debugging
    later; prune() only ever checks presence.
    """
    timestamp = datetime.now(timezone.utc).isoformat()
    (build_dir / MARKER_NAME).write_text(f"{version}\n{timestamp}\n")


def prune(builds_root: Path, keep: int, protect: str | None) -> None:
    """Delete all but the newest `keep` build folders, never touching `protect`.

    Two independent guards bound the blast radius of a misuse of this
    function, standalone-script or not:

    1. `builds_root` must resolve to `expected_builds_root()` — the fixed
       per-user path the calling plugin always uses. Anyone hand-running this
       against a shared folder (e.g. a shared builds folder with dozens of
       builds) gets a no-op, not a massacre. This fails safe rather than
       loud: a mismatch prints a warning and returns normally, because
       retention is best-effort and must never turn a successful extraction
       into a reported install failure.
    2. Only a folder containing MARKER_NAME is a prune candidate. A folder
       this script did not create — hand-placed, a symlink onto a share, or
       any build extracted before this guard existed — is never counted
       against the keep budget and never deleted.

    A folder that cannot be deleted (another editor holds a binary open) is a
    warning, not a failure — retention is best-effort by design.
    """
    if not builds_root.is_dir() or keep <= 0:
        return

    expected_root = expected_builds_root()
    try:
        is_expected_root = builds_root.resolve() == expected_root.resolve()
    except OSError:
        is_expected_root = False
    if not is_expected_root:
        print(
            f"warning: {builds_root} is not the Unreal Canvas install root "
            f"({expected_root}); skipping build retention",
            file=sys.stderr,
        )
        return

    try:
        entries = list(builds_root.iterdir())
    except OSError as err:
        print(
            f"warning: could not list {builds_root}: {err}; skipping build retention",
            file=sys.stderr,
        )
        return

    # mtime is read here, inside the guard, rather than in a sort key. A candidate can
    # vanish between the listing and the inspection — another editor pruning
    # concurrently, or the folder being removed by hand — and an unguarded stat() in a
    # sort key would raise out of prune(), out of install(), and be reported as an
    # install failure even though os.rename() has already placed the build
    # successfully. Retention is best-effort; it must never do that.
    dated: list[tuple[float, Path]] = []
    for p in entries:
        try:
            if p.is_dir() and not p.name.startswith(".tmp-") and (p / MARKER_NAME).is_file():
                dated.append((p.stat().st_mtime, p))
        except OSError as err:
            print(f"warning: skipping {p} during retention: {err}", file=sys.stderr)

    dated.sort(key=lambda item: item[0], reverse=True)
    candidates = [p for _, p in dated]

    survivors = 0
    for folder in candidates:
        if folder.name == protect:
            continue
        survivors += 1
        if survivors <= keep:
            continue
        try:
            shutil.rmtree(folder)
        except OSError as err:
            print(f"warning: could not prune {folder}: {err}", file=sys.stderr)


def install(zip_path: Path, dest: Path, expected_sha256: str, keep: int, protect: str | None) -> int:
    """Verify, extract, and atomically place `zip_path` at `dest`. Returns an exit code."""
    zip_path = Path(zip_path)
    dest = Path(dest)

    if not zip_path.is_file():
        print(f"error: zip not found: {zip_path}", file=sys.stderr)
        return EXIT_ZIP_MISSING

    progress(0, "Verifying download")
    if not verify_digest(zip_path, expected_sha256):
        print(f"error: sha256 mismatch for {zip_path}", file=sys.stderr)
        return EXIT_DIGEST_MISMATCH

    if dest.is_dir():
        # A directory is not enough: the plugin's version discovery only finds a build
        # by locating the server binary inside it, so "already installed" has to mean
        # "discovery will find this". Reporting OK for a directory without the binary
        # produces a silent infinite loop — the plugin records the version installed,
        # restarts, discovery finds nothing, the panel re-offers the install, and the
        # next attempt short-circuits right back here. Realistic causes: antivirus
        # quarantining an unsigned server binary, a disk cleaner, or a hand-made
        # folder at this path. prune() cannot clear it either (no MARKER_NAME).
        if _has_server_binary(dest):
            progress(100, "Already installed")
            return EXIT_OK

        print(
            f"error: {dest} exists but contains no Unreal Canvas server binary; "
            f"remove it and retry",
            file=sys.stderr,
        )
        return EXIT_RENAME_FAILED

    if dest.exists():
        # exists() alone is also true for a stray FILE at this path, and reporting
        # "Already installed" there is a trap: the plugin records the version as
        # installed and restarts, version discovery finds no server binary inside a
        # plain file, the panel re-offers the install, and every retry short-circuits
        # here — a silent loop no retry can break. prune() cannot clear it either,
        # since it is not a directory holding MARKER_NAME. Fail loudly and name the
        # path instead; deleting a file on a user's disk is not this script's call.
        print(
            f"error: {dest} already exists and is not a build directory; "
            f"remove it and retry",
            file=sys.stderr,
        )
        return EXIT_RENAME_FAILED

    dest.parent.mkdir(parents=True, exist_ok=True)

    # Reclaiming someone else's abandoned staging must never be the reason THIS install
    # fails, so it gets the same backstop as prune(): the function guards its own
    # filesystem calls, and this catches anything it grows later.
    try:
        _reap_orphaned_staging(dest.parent)
    except Exception as err:  # noqa: BLE001 - deliberately broad, see above
        print(f"warning: staging reclamation failed: {err}", file=sys.stderr)

    staging = Path(tempfile.mkdtemp(prefix=".tmp-", dir=str(dest.parent)))

    try:
        progress(10, "Extracting")
        with zipfile.ZipFile(zip_path) as archive:
            members = archive.infolist()
            total = max(len(members), 1)
            for index, member in enumerate(members):
                archive.extract(member, staging)
                if index % 25 == 0:
                    progress(10 + int(80 * index / total), "Extracting")
    except (OSError, zipfile.BadZipFile) as err:
        shutil.rmtree(staging, ignore_errors=True)
        print(f"error: extract failed: {err}", file=sys.stderr)
        return EXIT_EXTRACT_FAILED

    # Everything between the extract and the rename touches the filesystem and must be
    # guarded, or the exception escapes install() and main() as interpreter exit 1 —
    # outside this script's documented contract, and reported by the plugin only as a
    # generic failure. Worse, staging would leak: the rmtree calls live in the extract
    # and rename handlers, and a leaked '.tmp-*' tree is invisible to retention forever
    # because prune() excludes that prefix by design. So it is cleaned up here.
    try:
        # Restore the executable bit that zipfile.extract drops on POSIX.
        if os.name != "nt":
            for name in ("unrealcanvas-server", "unrealcanvas-server.exe"):
                binary = staging / name
                if binary.is_file():
                    binary.chmod(binary.stat().st_mode | 0o111)

        _write_marker(staging, dest.name)
    except OSError as err:
        shutil.rmtree(staging, ignore_errors=True)
        print(f"error: could not finalise staged build: {err}", file=sys.stderr)
        return EXIT_EXTRACT_FAILED

    try:
        progress(92, "Finalising")
        os.rename(staging, dest)
    except OSError as err:
        shutil.rmtree(staging, ignore_errors=True)
        print(f"error: could not place build at {dest}: {err}", file=sys.stderr)
        return EXIT_RENAME_FAILED

    # The build is already placed at this point, so nothing retention does may change
    # the outcome. prune() guards its own filesystem calls; this is the backstop that
    # keeps that promise true even if it grows a new unguarded one later.
    try:
        prune(dest.parent, keep, protect)
    except Exception as err:  # noqa: BLE001 - deliberately broad, see above
        print(f"warning: build retention failed: {err}", file=sys.stderr)

    progress(100, "Installed")
    return EXIT_OK


def main(argv: list[str] | None = None) -> int:
    parser = _BootstrapParser(description="Extract an Unreal Canvas server release zip.")
    parser.add_argument("--zip", required=True, type=Path, help="Path to the release zip")
    parser.add_argument("--dest", required=True, type=Path, help="Destination build folder")
    parser.add_argument("--expect-sha256", required=True, help="Expected sha256 of the zip")
    parser.add_argument("--keep", type=int, default=3, help="Build folders to retain")
    parser.add_argument("--protect", default=None, help="Version folder name that must never be pruned")
    args = parser.parse_args(argv)
    return install(args.zip, args.dest, args.expect_sha256, args.keep, args.protect)


if __name__ == "__main__":
    raise SystemExit(main())
