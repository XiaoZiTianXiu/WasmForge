#!/usr/bin/env python3
"""
Update the checked-in Lore SDK from an Artifactory nightly/release folder.

Nightlies publish one archive per binary and target triple; the ones the Lore
module needs are

    liblore-<V>-x86_64-pc-windows-msvc.zip        lore.dll, lore.dll.lib, lore.h, Lore_Licenses.txt
    liblore-<V>-x86_64-pc-windows-msvc-debug.zip  lore.dll.pdb
    lore-<V>-x86_64-pc-windows-msvc.zip           lore.exe (Windows CLI)
    liblore-<V>-aarch64-apple-darwin.tar.gz       liblore.dylib
    lore-<V>-aarch64-apple-darwin.tar.gz          lore (macOS CLI)

With --linux <folder> it also takes, from that (toolchain) folder,

    liblore-<L>-x86_64-unknown-linux-gnu.tar.gz   liblore.so
    lore-<L>-x86_64-unknown-linux-gnu.tar.gz      lore (Linux CLI)

This downloads only those archives, verifies them by sha256, extracts the
required members, checks the destinations out of source control (Perforce or
Lore, auto-detected), and overwrites the committed copies.

With --vsix it also updates the checked-in VS Code extension. The matching
plugin build is found by rewriting the nightly folder name into the SDK key the
plugin release folders are tagged with, e.g.

    ucs-lore/lore/epic/nightly/v0.12.1-nightly-1997_3895
      -> ucs-urc/vscode-plugin/releases/v1.50.116-sdk-0.12.1-nightly.1997.3895-private

Most nightlies have no corresponding plugin build, so --vsix is opt-in; when it
is passed and no build matches, the run aborts before anything is written.

Usage:
    set ARTIFACTORY_TOKEN=<identity-token>
    python update.py \\
        --source https://artifacts.ol.epicgames.net/artifactory/ucs-lore/lore/epic/nightly/v0.12.1-nightly-2017_3897 \\
        --target D:\\Lore\\FN \\
        [--linux https://artifacts.ol.epicgames.net/artifactory/ucs-lore/lore/epic/nightly/v0.12.1-nightly-2111_3912-toolchain_native-linux-v26_clang-20.1.8-rockylinux8] \\
        [--vsix]
		[--dry-run]

The Artifactory identity token is read from the ARTIFACTORY_TOKEN environment variable.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import PurePosixPath

# The Lore module lives at a fixed path relative to a repository root.
LORE_MODULE_REL = "Engine/Source/ThirdParty/Lore"

# The checked-in VS Code extension, also relative to a repository root.
VSIX_DEST_REL = ("Engine/Restricted/NotForLicensees/Source/Programs/SkeinVSCodeExtension/Extension/Lore.vsix")

# Artifactory repo path holding the VS Code plugin releases. Joined onto the
# '…/artifactory/' prefix taken from --source, so this follows the host.
VSIX_REPO_PATH = "ucs-urc/vscode-plugin/releases"

# Directory markers that identify a Lore workspace root (vs. Perforce).
LORE_MARKER_DIRS = (".lore", ".urc")

DOWNLOAD_CHUNK = 1024 * 1024  # 1 MiB


class Fatal(Exception):
    """A user-facing error that should abort with a clean message (no traceback)."""


# --------------------------------------------------------------------------- #
# URL / version derivation
# --------------------------------------------------------------------------- #
def derive_urls(source):
    """From a full Artifactory folder URL, derive (version, listing_url, download_base, prefix).

    listing_url uses the Storage API (…/artifactory/api/storage/<path>?list&deep=1);
    download_base is the raw folder URL (each file is download_base + '/' + name);
    prefix is everything up to and including '/artifactory/', reused to reach the
    vscode-plugin repo on the same host.
    """
    source = source.rstrip("/")
    if not source:
        raise Fatal("--source is empty")

    # Accept links copied from the web UI and rewrite them to the REST form:
    #   …/ui/repos/tree/<Tab>/<repo>/<path>  ->  …/artifactory/<repo>/<path>
    #   …/ui/native/<repo>/<path>            ->  …/artifactory/<repo>/<path>
    ui_match = re.match(r"^(https?://[^/]+)/ui/(?:repos/tree/[^/]+|native)/(.+)$", source)
    if ui_match:
        source = f"{ui_match.group(1)}/artifactory/{ui_match.group(2)}"

    version = source.rsplit("/", 1)[-1]
    if not version:
        raise Fatal(f"Could not derive a version segment from --source: {source!r}")

    marker = "/artifactory/"
    idx = source.find(marker)
    if idx == -1:
        raise Fatal(
            "--source does not look like an Artifactory URL "
            f"(missing '/artifactory/' segment): {source!r}"
        )

    prefix = source[: idx + len(marker)]          # '…/artifactory/'
    repo_path = source[idx + len(marker):]         # 'ucs-lore/lore/epic/nightly/<V>'
    listing_url = f"{prefix}api/storage/{repo_path}?list&deep=1&listFolders=0"
    return version, listing_url, source, prefix


# --------------------------------------------------------------------------- #
# HTTP helpers
# --------------------------------------------------------------------------- #
class _StripAuthOnRedirect(urllib.request.HTTPRedirectHandler):
    """Drop the Authorization header when a redirect crosses to another host.

    Artifactory answers large-file downloads with a 302 to a pre-signed S3 URL.
    That URL already carries its own auth in the query string, so re-sending our
    Bearer header makes S3 reject the request with HTTP 400 ("only one auth
    mechanism allowed"). Stripping it on cross-host redirects also avoids leaking
    the token to the redirect target.
    """

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        newreq = super().redirect_request(req, fp, code, msg, headers, newurl)
        if newreq is not None:
            old_host = urllib.parse.urlsplit(req.full_url).netloc
            new_host = urllib.parse.urlsplit(newurl).netloc
            if old_host != new_host:
                for h in list(newreq.headers):
                    if h.lower() == "authorization":
                        del newreq.headers[h]
        return newreq


_OPENER = urllib.request.build_opener(_StripAuthOnRedirect())


def _request(url, token):
    req = urllib.request.Request(url)
    req.add_header("Authorization", f"Bearer {token}")
    return req


def fetch_listing(listing_url, token):
    """Return the parsed JSON from the Storage API listing call."""
    try:
        with _OPENER.open(_request(listing_url, token)) as resp:
            data = resp.read()
    except urllib.error.HTTPError as exc:
        detail = ""
        try:
            detail = exc.read().decode("utf-8", "replace").strip()
        except Exception:
            pass
        raise Fatal(
            f"Artifactory listing request failed: HTTP {exc.code} {exc.reason}\n"
            f"  URL: {listing_url}\n"
            + (f"  Body: {detail}\n" if detail else "")
            + ("  (401/403 usually means ARTIFACTORY_TOKEN is missing or expired.)"
               if exc.code in (401, 403) else "")
        )
    except urllib.error.URLError as exc:
        raise Fatal(f"Could not reach Artifactory: {exc.reason}\n  URL: {listing_url}")

    try:
        return json.loads(data)
    except json.JSONDecodeError as exc:
        raise Fatal(f"Artifactory listing was not valid JSON: {exc}")


def download_verified(url, dest_path, token, expected_sha256):
    """Stream `url` to `dest_path`, computing sha256; abort on mismatch."""
    hasher = hashlib.sha256()
    try:
        with _OPENER.open(_request(url, token)) as resp, open(dest_path, "wb") as out:
            while True:
                chunk = resp.read(DOWNLOAD_CHUNK)
                if not chunk:
                    break
                hasher.update(chunk)
                out.write(chunk)
    except urllib.error.HTTPError as exc:
        raise Fatal(f"Download failed: HTTP {exc.code} {exc.reason}\n  URL: {url}")
    except urllib.error.URLError as exc:
        raise Fatal(f"Download failed: {exc.reason}\n  URL: {url}")

    actual = hasher.hexdigest()
    if expected_sha256 and actual.lower() != expected_sha256.lower():
        raise Fatal(
            "sha256 mismatch — download corrupted, aborting before any files were overwritten.\n"
            f"  URL:      {url}\n"
            f"  expected: {expected_sha256}\n"
            f"  actual:   {actual}"
        )
    return actual


# --------------------------------------------------------------------------- #
# Source selection
# --------------------------------------------------------------------------- #
def build_selectors(version):
    """Return a list of (label, archive_name, {member: [dest_relpaths...]}).

    Archive names are exact, so `loreserver-*`, the msi, the Linux liblore, and
    the CLI debug archives are all excluded. Destinations are relative to the Lore module
    directory. lore.h and Lore_Licenses.txt also ship in the macOS archive; the
    Windows copies are the ones taken.
    """
    win64 = "SDK/Bin/Win64"
    return [
        ("Windows SDK", f"liblore-{version}-x86_64-pc-windows-msvc.zip", {
            "lore.dll":          [f"{win64}/lore.dll"],
            "lore.dll.lib":      ["SDK/Lib/Win64/lore.dll.lib"],
            "lore.h":            ["SDK/Include/lore.h"],
            "Lore_Licenses.txt": ["ThirdPartyNotices/Lore_Licenses.txt"],
        }),
        # lore.dll references 'lore.pdb' for debuggers, while Lore.Build.cs
        # stages 'lore.dll.pdb', so the PDB is checked in under both names.
        ("Windows SDK symbols", f"liblore-{version}-x86_64-pc-windows-msvc-debug.zip", {
            "lore.dll.pdb":      [f"{win64}/lore.dll.pdb", f"{win64}/lore.pdb"],
        }),
        ("Windows CLI", f"lore-{version}-x86_64-pc-windows-msvc.zip", {
            "lore.exe":          [f"{win64}/lore.exe"],
        }),
        ("macOS SDK", f"liblore-{version}-aarch64-apple-darwin.tar.gz", {
            "liblore.dylib":     ["SDK/Bin/Mac/lore.dylib"],
        }),
        ("macOS CLI", f"lore-{version}-aarch64-apple-darwin.tar.gz", {
            "lore":              ["SDK/Bin/Mac/lore"],
        }),
    ]


def build_linux_selectors(version):
    """Selectors for the --linux folder (a separately built Linux toolchain nightly)."""
    linux = "SDK/Bin/Linux"
    return [
        ("Linux SDK", f"liblore-{version}-x86_64-unknown-linux-gnu.tar.gz", {
            "liblore.so":        [f"{linux}/liblore.so"],
        }),
        ("Linux CLI", f"lore-{version}-x86_64-unknown-linux-gnu.tar.gz", {
            "lore":              [f"{linux}/lore"],
        }),
    ]


def resolve_sources(listing, selectors):
    """Find each required archive in the listing.

    Returns list of dicts: {label, name, sha256, size, members}. Aborts if any
    archive is missing.
    """
    files = listing.get("files") or []
    # Each entry's 'uri' is like '/lore-v0.12.1-....zip'; strip the leading slash.
    entries = {}
    for f in files:
        if f.get("folder"):
            continue
        name = PurePosixPath(f.get("uri", "")).name
        if name:
            entries[name] = f

    selected = []
    missing = []
    for label, name, members in selectors:
        f = entries.get(name)
        if f is None:
            missing.append(f"  [{label}] {name}")
            continue
        selected.append({
            "label": label,
            "name": name,
            "sha256": f.get("sha2"),
            "size": f.get("size"),
            "members": members,
        })

    if missing:
        available = "\n".join(f"    {n}" for n in sorted(entries))
        raise Fatal(
            "Required archives are missing from the source folder:\n"
            + "\n".join(missing)
            + "\n\n  Files available under the source folder:\n"
            + available
        )
    return selected


def _member_key(name):
    """Normalise an archive member name, e.g. './lore.h' -> 'lore.h'."""
    parts = [p for p in name.replace("\\", "/").split("/") if p not in ("", ".")]
    return "/".join(parts)


def extract_members(archive_path, members, out_dir):
    """Extract the named top-level `members` of a .zip or .tar.gz into `out_dir`.

    Members are written under the names we asked for, never the archive's own
    paths, so a hostile member name cannot escape `out_dir`. Returns
    {member: extracted_path}; aborts if any member is missing.
    """
    os.makedirs(out_dir, exist_ok=True)
    wanted = set(members)
    found = {}

    def _write(key, src):
        path = os.path.join(out_dir, key)
        with open(path, "wb") as out:
            shutil.copyfileobj(src, out, DOWNLOAD_CHUNK)
        found[key] = path

    try:
        if archive_path.endswith(".zip"):
            with zipfile.ZipFile(archive_path) as zf:
                infos = [i for i in zf.infolist() if not i.is_dir()]
                contents = [i.filename for i in infos]
                for info in infos:
                    key = _member_key(info.filename)
                    if key in wanted:
                        with zf.open(info) as src:
                            _write(key, src)
        elif archive_path.endswith(".tar.gz"):
            with tarfile.open(archive_path, "r:gz") as tf:
                infos = [m for m in tf.getmembers() if m.isfile()]
                contents = [m.name for m in infos]
                for info in infos:
                    key = _member_key(info.name)
                    if key in wanted:
                        with tf.extractfile(info) as src:
                            _write(key, src)
        else:
            raise Fatal(f"Unsupported archive type: {archive_path}")
    except (zipfile.BadZipFile, tarfile.TarError) as exc:
        raise Fatal(f"Could not read archive {os.path.basename(archive_path)}: {exc}")

    absent = sorted(wanted - found.keys())
    if absent:
        raise Fatal(
            f"{os.path.basename(archive_path)} is missing expected member(s): "
            + ", ".join(absent)
            + "\n  Archive contents:\n"
            + "\n".join(f"    {n}" for n in sorted(contents))
        )
    return found


# --------------------------------------------------------------------------- #
# VS Code extension (.vsix) selection
# --------------------------------------------------------------------------- #
# A plugin release folder is '<pluginver>-sdk-<sdkkey>[-<qualifier>]-private',
# e.g. 'v1.36.72-sdk-0.9.1-nightly.967.3782-private'. Only the leading plugin
# version is needed here; the sdk key is matched as a literal substring.
_PLUGIN_VERSION_RX = re.compile(r"^v(\d+(?:\.\d+)*)-sdk-")

# Exactly one Windows artifact per release folder.
_VSIX_WIN64_RX = re.compile(r"^urc-vscode-win32-x64-.*\.vsix$", re.IGNORECASE)


def sdk_key_from_version(version):
    """Rewrite a nightly folder name into the SDK key used by plugin releases.

    The nightly folder joins the two build numbers with '-' and '_', while the
    plugin release folders spell the same pair with dots:

        'v0.9.1-nightly-967_3782' -> '0.9.1-nightly.967.3782'
    """
    stem = version[1:] if version.startswith("v") else version
    key, n = re.subn(r"-(\d+)_(\d+)$", r".\1.\2", stem)
    if n != 1:
        raise Fatal(
            f"Cannot derive a plugin SDK key from the source version {version!r}.\n"
            "  Expected a nightly folder name ending in '-<build>_<build>', "
            "e.g. 'v0.9.1-nightly-967_3782'."
        )
    return key


def _plugin_sort_key(dotted):
    """Numeric sort key for a dotted plugin version, so v1.36.72 > v1.29.48."""
    return tuple(int(part) for part in dotted.split("."))


def find_vsix_folder(prefix, sdk_key, token):
    """Return the release folder name tagged with `sdk_key`.

    Several plugin versions can be published against one SDK build; the highest
    plugin version wins.
    """
    listing_url = f"{prefix}api/storage/{VSIX_REPO_PATH}?list&deep=0&listFolders=1"
    listing = fetch_listing(listing_url, token)

    marker = f"-sdk-{sdk_key}"
    candidates = []
    for f in listing.get("files") or []:
        name = PurePosixPath(f.get("uri", "")).name
        if not name:
            continue
        idx = name.find(marker)
        if idx == -1:
            continue
        # Require a '-' (or end of name) after the key so that a longer build
        # number cannot match a shorter one as a prefix.
        tail = name[idx + len(marker):]
        if tail and not tail.startswith("-"):
            continue
        m = _PLUGIN_VERSION_RX.match(name)
        if m:
            candidates.append((_plugin_sort_key(m.group(1)), name))

    if not candidates:
        raise Fatal(
            f"No VS Code plugin release is tagged with SDK key {sdk_key!r}.\n"
            f"  Looked in: {prefix}{VSIX_REPO_PATH}\n"
            "  Most nightlies have no plugin build; re-run without --vsix to update "
            "the SDK binaries only."
        )

    candidates.sort()
    folder = candidates[-1][1]
    if len(candidates) > 1:
        others = ", ".join(n for _, n in candidates[:-1])
        print(f"  note: {len(candidates)} plugin versions match this SDK; "
              f"taking the highest.\n        ignored: {others}")
    return folder


def resolve_vsix(prefix, sdk_key, token):
    """Resolve the win32-x64 .vsix for `sdk_key` into a selection entry."""
    folder = find_vsix_folder(prefix, sdk_key, token)
    folder_path = f"{VSIX_REPO_PATH}/{folder}"
    listing = fetch_listing(
        f"{prefix}api/storage/{folder_path}?list&deep=1&listFolders=0", token)

    matches = []
    for f in listing.get("files") or []:
        if f.get("folder"):
            continue
        name = PurePosixPath(f.get("uri", "")).name
        if name and _VSIX_WIN64_RX.match(name):
            matches.append((name, f))

    if len(matches) != 1:
        available = "\n".join(
            f"    {PurePosixPath(f.get('uri', '')).name}"
            for f in (listing.get("files") or []))
        raise Fatal(
            f"Expected exactly one win32-x64 .vsix in {folder}, found {len(matches)}.\n"
            f"  Files in that folder:\n{available}"
        )

    name, f = matches[0]
    return {
        "label": "VS Code extension",
        "name": name,
        "sha256": f.get("sha2"),
        "size": f.get("size"),
        # Not an archive: the download itself is the single "member".
        "archive": False,
        "members": {name: [VSIX_DEST_REL]},
        "base": f"{prefix}{folder_path}",
    }


# --------------------------------------------------------------------------- #
# Source-control detection & checkout
# --------------------------------------------------------------------------- #
def detect_vcs(target):
    """Return (vcs, root) by looking for a .lore/.urc dir at/above target.

    vcs is 'lore' or 'perforce'. root is the directory source-control commands
    must run from: the Lore workspace root (lore resolves the repository from
    the working directory, not from the paths it is given), or `target` itself
    for Perforce (so P4CONFIG lookup starts inside the workspace).
    """
    d = os.path.abspath(target)
    while True:
        for marker in LORE_MARKER_DIRS:
            if os.path.isdir(os.path.join(d, marker)):
                return "lore", d
        parent = os.path.dirname(d)
        if parent == d:      # reached filesystem root
            return "perforce", os.path.abspath(target)
        d = parent


def run(cmd, cwd=None):
    """Run a command, returning (ok, combined_output)."""
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, check=False, cwd=cwd)
    except FileNotFoundError:
        return False, f"command not found: {cmd[0]}"
    out = (proc.stdout or "") + (proc.stderr or "")
    return proc.returncode == 0, out.strip()


def checkout_perforce(paths, root):
    """p4 edit each target path so it becomes writable and joins the pending CL."""
    print("Perforce: opening files for edit (p4 edit)...")
    for p in paths:
        ok, out = run(["p4", "edit", p], cwd=root)
        status = "ok" if ok else "FAILED"
        print(f"  [{status}] p4 edit {p}")
        if out:
            print(f"          {out}")
        if not ok:
            raise Fatal(
                f"'p4 edit' failed for {p}. Is a P4 client configured for this path? "
                "Aborting before overwriting files."
            )


def register_lore(paths, root):
    """Stage the target paths in the Lore workspace rooted at `root`.

    Per `lore stage --help`, a *specific file path* is checked against the
    filesystem and staged if its on-disk content differs from the current
    revision, regardless of its dirty flag — so we do NOT need `lore dirty`
    first, and files that already match the committed revision correctly stage
    nothing.
    """
    print("Lore: staging changed files (lore stage)...")
    ok, out = run(["lore", "--repository", root, "stage", *paths, "--scan"], cwd=root)
    if out:
        for line in out.splitlines():
            print(f"  {line}")
    if not ok:
        # Non-fatal: files are already written to disk; the user can stage manually.
        print("  (warning: 'lore stage' returned non-zero; run 'lore status' and stage manually)")


# --------------------------------------------------------------------------- #
# Main
# --------------------------------------------------------------------------- #
def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Update the checked-in Lore SDK from an Artifactory folder.")
    parser.add_argument(
        "--source", required=True,
        help="Full Artifactory folder URL "
             "(e.g. https://artifacts.ol.epicgames.net/ui/native/ucs-lore/lore/epic/nightly/"
             "v0.12.1-nightly-2017_3897)")
    parser.add_argument(
        "--target", required=True,
        help=r"Repository root (e.g. D:\Lore\FN or D:\FN\Main)")
    parser.add_argument(
        "--linux",
        help="Artifactory folder URL of a Linux toolchain build to take liblore.so and the "
             "Linux lore CLI from (e.g. https://artifacts.ol.epicgames.net/ui/native/ucs-lore/"
             "lore/epic/nightly/v0.12.1-nightly-2111_3912-toolchain_native-linux-v26_clang-"
             "20.1.8-rockylinux8)")
    parser.add_argument(
        "--vsix", action="store_true",
        help="Also update the checked-in VS Code extension from the matching plugin "
             "release. Most nightlies have no plugin build, so this is opt-in; when it "
             "is passed and nothing matches, the run aborts.")
    parser.add_argument(
        "--dry-run", action="store_true",
        help="Resolve and print the source->destination mapping, then stop before downloading.")
    args = parser.parse_args(argv)

    version, listing_url, download_base, prefix = derive_urls(args.source)

    repo_root = os.path.abspath(args.target)
    lore_dir = os.path.join(repo_root, *LORE_MODULE_REL.split("/"))
    if not os.path.isdir(lore_dir):
        raise Fatal(
            f"Lore module directory not found under --target:\n  {lore_dir}\n"
            f"  (expected <target>/{LORE_MODULE_REL})")

    if args.vsix:
        vsix_dir = os.path.dirname(os.path.join(repo_root, *VSIX_DEST_REL.split("/")))
        if not os.path.isdir(vsix_dir):
            raise Fatal(
                f"--vsix was passed but the extension directory does not exist:\n  {vsix_dir}\n"
                f"  (expected <target>/{os.path.dirname(VSIX_DEST_REL)})")

    token = os.environ.get("ARTIFACTORY_TOKEN")
    if not token:
        raise Fatal("ARTIFACTORY_TOKEN environment variable is not set. "
                    "Export your Artifactory identity token and re-run.")

    print(f"Source version : {version}")
    print(f"Source URL     : {listing_url}")
    print(f"Target dir     : {lore_dir}")

    listing = fetch_listing(listing_url, token)
    selected = resolve_sources(listing, build_selectors(version))

    # SDK archives all come from the source folder and land under the Lore module.
    for s in selected:
        s["archive"] = True
        s["base"] = download_base
        s["root"] = lore_dir

    # Linux binaries come from their own toolchain folder, with its own version.
    if args.linux:
        linux_version, linux_listing_url, linux_base, _ = derive_urls(args.linux)
        print(f"\nLinux version  : {linux_version}")
        print(f"Linux URL      : {linux_listing_url}")
        linux = resolve_sources(fetch_listing(linux_listing_url, token),
                                build_linux_selectors(linux_version))
        for s in linux:
            s["archive"] = True
            s["base"] = linux_base
            s["root"] = lore_dir
        selected += linux

    # The plugin lives in a different repo path and lands at the repository root,
    # so it carries its own base URL and destination root.
    if args.vsix:
        sdk_key = sdk_key_from_version(version)
        print(f"\nPlugin SDK key : {sdk_key}")
        vsix = resolve_vsix(prefix, sdk_key, token)
        vsix["root"] = repo_root
        selected.append(vsix)

    # Show the resolved plan.
    print("\nResolved artifacts:")
    for s in selected:
        size_mb = (s["size"] and f"{int(s['size']) / (1024 * 1024):.1f} MiB") or "?"
        print(f"  [{s['label']}] {s['name']}  ({size_mb})")
        print(f"      sha256: {s['sha256']}")
        for member, dests in s["members"].items():
            if s["archive"]:
                print(f"      {member}")
            for d in dests:
                print(f"        -> {os.path.join(s['root'], *d.split('/'))}")

    # Final flat list of destination absolute paths (pdb appears twice).
    dest_abs = [os.path.join(s["root"], *d.split("/"))
                for s in selected for dests in s["members"].values() for d in dests]

    if args.dry_run:
        print(f"\n[dry-run] Would write {len(dest_abs)} file(s). No changes made.")
        return 0

    # Download+verify+extract everything into a temp dir before touching the tree.
    tmp = tempfile.mkdtemp(prefix="lore_sdk_")
    try:
        print("\nDownloading + verifying (temp staging)...")
        download_dir = os.path.join(tmp, "download")
        os.makedirs(download_dir)
        for i, s in enumerate(selected):
            staged = os.path.join(download_dir, s["name"])
            url = f"{s['base']}/{s['name']}"
            print(f"  {s['name']} ...", flush=True)
            download_verified(url, staged, token, s["sha256"])
            print("    ok (sha256 verified)")
            if s["archive"]:
                # One directory per archive: member names (lore.h, Lore_Licenses.txt)
                # repeat across archives.
                s["staged"] = extract_members(
                    staged, s["members"], os.path.join(tmp, "extract", str(i)))
                print(f"    extracted {', '.join(s['members'])}")
            else:
                s["staged"] = {s["name"]: staged}

        # Detect VCS and check out the exact destination set.
        vcs, vcs_root = detect_vcs(repo_root)
        print(f"\nDetected source control: {vcs} ({vcs_root})")

        if vcs == "perforce":
            # p4 edit BEFORE overwriting (files are read-only until then).
            existing = [p for p in dest_abs if os.path.exists(p)]
            checkout_perforce(existing, vcs_root)

        # Copy staged files over destinations (creating dirs as needed).
        print("\nOverwriting SDK files...")
        for s in selected:
            for member, dests in s["members"].items():
                for d in dests:
                    dst = os.path.join(s["root"], *d.split("/"))
                    os.makedirs(os.path.dirname(dst), exist_ok=True)
                    shutil.copyfile(s["staged"][member], dst)
                    print(f"  wrote {dst}")

        if vcs == "lore":
            # Files are already writable; register the change after writing.
            register_lore(dest_abs, vcs_root)

        print(f"\nDone. Updated {len(dest_abs)} file(s) for version {version}.")
        if vcs == "perforce":
            print("Review with 'p4 opened' and submit when ready.")
        else:
            print("Review with 'lore status' and commit when ready.")
        print("Reminder: rebuild the Lore module / editor to confirm the new binaries link "
              "(manual step; this script does not build).")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Fatal as err:
        print(f"\nERROR: {err}", file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        print("\nInterrupted.", file=sys.stderr)
        sys.exit(130)
