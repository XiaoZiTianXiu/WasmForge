#!/usr/bin/env python3
"""The page's WebGPU prewarm pack: from captures of a staged game to WebGPUPrewarm-<shader format>.json.

A capture is the OPFS file logs/webgpu-capture.json that the page writes with ?prewarm=capture (Build/Template/wasm-prewarm.js):
every shader module, bind group layout, pipeline layout and pipeline the engine created on the page's device, with canonical
descriptors and page times. Pull it with `webrun.py run ... --pull logs/webgpu-capture.json <dest>`.

The pack holds each object the engine created before it was ready (plus --after-ready seconds), once: the pipelines (those the
RHI cannot wait for first: compute pipelines, and render pipelines that write depth or stencil; then the others; each group in
the order the engine first asked for them), the modules and layouts they need, then every other module and layout made in that
window. Its header names the shader format, the stage's stamp (the page refuses a pack whose stamp differs from the stage it
runs on), the capture's canvas format, the in-flight cap and the per-frame module budget.

  python prewarm_pack.py pack <capture.json>... --stage <staged Wasm dir> --out <dir> [--after-ready S] [--in-flight N]
                              [--module-kb-per-frame KB] [--log <console log of the first capture's load>]
  python prewarm_pack.py stamp <staged Wasm dir> <forward|deferred|desktop>
  python prewarm_pack.py install <pack.json>... --stage <staged Wasm dir>
  python prewarm_pack.py make --stage <staged Wasm dir> [--tiers forward,deferred] [--loads 2] [--project-dir <Project>]
                              [--max-pipelines N] [--work <dir>] [--args "<UE arguments, e.g. a map>"]
  python prewarm_pack.py selftest

`install` puts packs into a staged build: the file in <Project>/Content/, its entries in the stage's file lists
(wasm-cache.json and wasm-manifest.json) and its Brotli sibling as UAT packaged the stage. Every command reads a packaged
stage: wasm-cache.json marks one whose lists match its files (UAT's Package writes it last; a stage command removes it,
and the run step then packages the stage again), and install, like Package, removes it before it changes the stage and
writes it last (update_stage_binaries.py does not follow this rule yet). One UAT command or web tool works on a stage at
a time: install holds the stage's lock (stage_lock.py) from before it reads the stage until after its last write, make
for its whole run, and either is refused (exit 3) while another holds it.
Tiers are the page's ids (wasm-compat.js): forward (mobile is its old name), deferred and desktop, one pack per shader format.
`make` is the release step: on a machine with a GPU and Chrome it loads the staged build --loads times per tier (by default
every tier the stage's wasm-tiers.json lists) with
`?prewarm=capture` (webrun.py, cold profile, boot fixture), packs the captures, installs the packs into the stage and, with
--project-dir, copies them to <Project>/Build/Wasm/PipelinePrewarm/ so the next UAT stage carries them. Run it after every
cook that changes shaders or the game binary: the page ignores a pack whose stamp differs from the stage.

Several captures of the same stage and tier merge by content (each object named by a hash of its kind and descriptor), so a
pack can hold the union of several loads. Stage the result by copying it to <Project>/Build/Wasm/PipelinePrewarm/ (UAT stages it
next to the pipeline lists, in the project's Content folder), or put it into a staged build with `install`.
"""
import argparse
import gzip
import hashlib
import json
import os
import re
import sys
import tempfile
from contextlib import ExitStack, contextmanager
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))   # stage_lock.py, beside this file (-I leaves its folder out)
import stage_lock  # noqa: E402

FORMAT = {"desktop": "SF_WEBGPU_SM5", "forward": "SF_WEBGPU_ES3_1", "deferred": "SF_WEBGPU_ES3_1_DEFERRED"}
PLATFORM = {"desktop": "SP_WEBGPU_SM5", "forward": "SP_WEBGPU_ES3_1", "deferred": "SP_WEBGPU_ES3_1_DEFERRED"}
TIER_ALIAS = {"mobile": "forward"}   # the forward tier's id before the deferred tier (older captures and packs)


def tier_id(tier):
    return TIER_ALIAS.get(tier, tier)


def stage_tiers(stage: Path):
    """The tiers a stage was cooked for (UAT's wasm-tiers.json): forward always, deferred and desktop where listed"""
    try:
        info = json.loads((stage / "wasm-tiers.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        info = {}
    platforms = info.get("shaderPlatforms") or []
    return (["forward"] + (["deferred"] if info.get("deferred") is True or "ES3_1_DEFERRED" in platforms else [])
            + (["desktop"] if info.get("sm5") is True or "SM5" in platforms else []))
PIPELINE_KINDS = ("compute", "render")


def leb128(data, pos):
    value = shift = 0
    while True:
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        shift += 7
        if byte < 0x80:
            return value, pos


def code_hash(path: Path) -> str:
    """sha1 of a WebAssembly binary's sections other than its data section and custom sections (WasmPlatform.Automation.cs
    CodeHashOf: keep the two in step). The data section holds the build time, so two builds of one source give the same hash."""
    data = path.read_bytes()
    if data[:4] != b"\0asm":
        raise SystemExit(f"prewarm_pack: {path} is not a WebAssembly binary")
    digest = hashlib.sha1()
    pos = 8
    while pos < len(data):
        section = data[pos]
        size, start = leb128(data, pos + 1)
        if section not in (0, 11):
            digest.update(bytes([section]))
            digest.update(data[start:start + size])
        pos = start + size
    return digest.hexdigest()


def with_code(stage: Path, entries):
    """The listing with each game binary's "code" hash, computed from the staged file where UAT did not write it."""
    for e in entries:
        url = e.get("url")
        if isinstance(url, str) and re.search(r"/Binaries/Wasm/[^/]+\.wasm$", url) and not e.get("code") and (stage / url).exists():
            e["code"] = code_hash(stage / url)
    return entries


def stamp_files(entries, tier):
    """The lines the stamp covers (wasm-prewarm.js stampFiles: keep the two in step). With the game binaries' code hashes in
    the listing: the shader format and those hashes; the code decides every descriptor the page reproduces, and descriptor
    matching absorbs the shaders a recook changes. Without them (an older stage): the files' "url sha1" lines of the game
    binaries and the tier's shader libraries and global shader map, plus the containers' tables of contents for a tier whose
    libraries are inside the containers."""
    fmt, platform = FORMAT[tier_id(tier)], PLATFORM[tier_id(tier)]
    binaries = [e for e in entries if isinstance(e.get("url"), str) and re.search(r"/Binaries/Wasm/[^/]+\.wasm$", e["url"])]
    if binaries and all(e.get("code") for e in binaries):
        return sorted([f"format {fmt}"] + [f"code {e['code']}" for e in binaries])
    listed = [e for e in entries if isinstance(e.get("url"), str) and e.get("sha1")]

    def library(url):
        return bool(re.search(r"/ShaderArchive-[^/]+\.ushaderbytecode$", url)) and f"-{fmt}-" in url

    loose_libraries = any(library(e["url"]) for e in listed)
    out = []
    for e in listed:
        url = e["url"]
        if (re.search(r"/Binaries/Wasm/[^/]+\.wasm$", url) or library(url) or url.endswith(f"GlobalShaderCache-{platform}.bin")
                or (not loose_libraries and re.search(r"/Content/Paks/[^/]+\.utoc$", url))):
            out.append(f"{url} {e['sha1']}")
    return sorted(out)


def stamps_of_stage(stage: Path, tier):
    """The stamps a capture made on this stage may name: the page uses the code-hash stamp when the stage's listing has the
    binaries' code hashes and the file-based stamp otherwise (an older stage); install writes the code hashes, so after it the
    page uses the code-hash stamp, which is the one a pack carries."""
    listed = read_listing(stage)
    return {stamp_of(listed, tier), stamp_of(with_code(stage, [dict(e) for e in listed]), tier)}


def stamp_of(entries, tier):
    return hashlib.sha1("\n".join(stamp_files(entries, tier)).encode("utf-8")).hexdigest()


def read_listing(stage: Path):
    path = stage / "wasm-cache.json"
    if not path.is_file():
        raise SystemExit(f"prewarm_pack: {stage} has no wasm-cache.json: package it first (a stage command, or a package "
                         "or web tool that stopped part way, removes it)")
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, list):
        raise SystemExit(f"{path} is not a file list")
    return data


def refs(value, out):
    """Every {"$": id} reference inside a canonical descriptor, in order."""
    if isinstance(value, dict):
        if set(value) == {"$"}:
            out.append(value["$"])
            return out
        for v in value.values():
            refs(v, out)
    elif isinstance(value, list):
        for v in value:
            refs(v, out)
    return out


def urgent(call) -> bool:
    """A pipeline whose use the RHI cannot skip while it compiles: compute (a dispatch is never skipped), or render that writes
    depth or stencil (made synchronously at its draw)."""
    if call["kind"] == "compute":
        return True
    ds = call["desc"].get("depthStencil") or {}
    if ds.get("depthWriteEnabled"):
        return True
    for face in ("stencilFront", "stencilBack"):
        ops = ds.get(face) or {}
        if any(ops.get(k, "keep") != "keep" for k in ("failOp", "depthFailOp", "passOp")) and ds.get("stencilWriteMask", 0xFFFFFFFF) != 0:
            return True
    return False


def with_content_ids(capture):
    """The capture's calls with each object's id replaced by a hash of its kind and descriptor (the objects it references
    named by their own content ids): captures number objects in creation order, which differs between loads."""
    content = {}

    def rename(value):
        if isinstance(value, dict):
            if set(value) == {"$"}:
                return {"$": content.get(value["$"], value["$"])}
            return {k: rename(v) for k, v in value.items()}
        if isinstance(value, list):
            return [rename(v) for v in value]
        return value

    out = []
    for c in capture.get("calls") or []:
        c = dict(c)
        if "desc" in c and not c.get("dup"):
            desc = rename(c["desc"])
            key = c["kind"] + json.dumps(desc, sort_keys=True, separators=(",", ":"))
            content.setdefault(c["id"], c["kind"][0] + hashlib.sha1(key.encode("utf-8")).hexdigest()[:16])
            c["desc"] = desc
        c["id"] = content.get(c["id"], c["id"])
        out.append(c)
    return out


def build(captures, stamp, after_ready=8.0, in_flight=16, module_kb_per_frame=128, max_pipelines=0):
    tiers = {tier_id(c.get("tier")) for c in captures}
    if len(tiers) != 1 or next(iter(tiers)) not in FORMAT:
        raise ValueError(f"the captures must be of one tier (forward, deferred or desktop), not {sorted(map(str, tiers))}")
    tier = next(iter(tiers))
    canvas = {c.get("canvas_format") for c in captures}
    if len(canvas) != 1:
        raise ValueError(f"the captures were made with different canvas formats: {sorted(map(str, canvas))}")
    calls = []
    for n, one in enumerate(captures):
        ready = (one.get("marks") or {}).get("ready")
        limit = None if ready is None else ready + after_ready * 1000
        for c in (with_content_ids(one) if len(captures) > 1 else [dict(c) for c in one.get("calls") or []]):
            c["before"] = limit is None or c.get("t", 0) <= limit
            c["capture"] = n
            calls.append(c)
    before = [c for c in calls if c["before"]]
    first = {}
    for c in calls:
        if not c.get("dup") and "desc" in c and c["id"] not in first:
            first[c["id"]] = c
    first_t = {}
    for c in before:
        first_t[c["id"]] = min(first_t.get(c["id"], float("inf")), c.get("t", 0))
    used = sorted(first_t, key=lambda i: first_t[i])

    pipelines = []
    for urgent_group in (True, False):
        for i in used:
            c = first.get(i)
            if not c or c["kind"] not in PIPELINE_KINDS or c.get("error") or urgent(c) != urgent_group:
                continue
            pipelines.append({"id": i, "kind": c["kind"], "desc": c["desc"]})

    # --max-pipelines: those the RHI cannot wait for are first in the list, so a cap keeps them and drops the latest others
    # (a machine with fewer compile threads gets through fewer pipelines in the download window)
    dropped_pipelines = max(0, len(pipelines) - max_pipelines) if max_pipelines > 0 else 0
    if dropped_pipelines:
        pipelines = pipelines[:max_pipelines]
    needed, stack = set(), [p["id"] for p in pipelines]
    while stack:
        c = first.get(stack.pop())
        if not c:
            continue
        for r in refs(c["desc"], []):
            if r not in needed:
                needed.add(r)
                stack.append(r)
    for i in used:
        c = first.get(i)
        if c and c["kind"] in ("module", "bgl", "layout"):
            needed.add(i)
    missing = sorted(i for i in needed if i not in first)
    order = {i: n for n, i in enumerate(used)}

    def of(kind):
        ids = [i for i in needed if i in first and first[i]["kind"] == kind]
        return [{"id": i, "desc": first[i]["desc"]} for i in sorted(ids, key=lambda i: order.get(i, len(order)))]

    pack = {
        "version": 1,
        "tier": tier,
        "format": FORMAT[tier],
        "stamp": stamp,
        "canvas_format": next(iter(canvas)),
        "in_flight": in_flight,
        "module_kb_per_frame": module_kb_per_frame,
        "captured": {"captures": len(captures), "at": [c.get("at") for c in captures], "ua": captures[0].get("ua"),
                     "after_ready_s": after_ready},
        "modules": of("module"),
        "bgls": of("bgl"),
        "layouts": of("layout"),
        "pipelines": pipelines,
    }
    counts_before = {}
    for c in before:
        if c["capture"] == 0:
            counts_before[c["kind"]] = counts_before.get(c["kind"], 0) + 1
    report = {
        "tier": tier,
        "captures": len(captures),
        "calls_total": len(calls),
        "calls_in_window": len(before),
        "first_capture_calls_in_window_by_kind": counts_before,
        "unique": {k: len(pack[k]) for k in ("modules", "bgls", "layouts", "pipelines")},
        "pipelines_by_kind": {k: sum(1 for p in pipelines if p["kind"] == k) for k in PIPELINE_KINDS},
        "urgent_pipelines": sum(1 for p in pipelines if urgent(p)),
        "missing_refs": missing[:20],
        "pipelines_dropped_by_cap": dropped_pipelines,
        "wgsl_bytes": sum(len(m["desc"].get("code", "")) for m in pack["modules"]),
    }
    return pack, report


def compressed_size(data: bytes):
    try:
        import brotli  # type: ignore
        return len(brotli.compress(data, quality=11)), "brotli"
    except ImportError:
        return len(gzip.compress(data, 9)), "gzip-9 (no brotli module)"


def log_counts(path: Path):
    """The RHI's own module and pipeline lines before the ready line (-WebGPUPipelineLog)."""
    modules = pipelines = 0
    ready = False
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if "UE_RUN READY" in line:
            ready = True
            break
        if "WebGPU module:" in line:
            modules += 1
        if "WebGPU pipeline time:" in line:
            pipelines += 1
    return {"modules": modules, "pipelines": pipelines, "saw_ready": ready}


def cmd_pack(args):
    captures = [json.loads(Path(p).read_text(encoding="utf-8")) for p in args.capture]
    tier = tier_id(captures[0].get("tier"))
    if tier not in FORMAT:
        print(f"prewarm_pack: {args.capture[0]} has no tier (the page could not tell the tier from its start arguments)", file=sys.stderr)
        return 2
    stage = Path(args.stage)
    stamp = stamp_of(with_code(stage, read_listing(stage)), tier)
    accepted = stamps_of_stage(stage, tier)
    stale = [p for p, c in zip(args.capture, captures) if c.get("stamp") and c["stamp"] not in accepted]
    if stale:
        print(f"prewarm_pack: captured on another build than {stage}: {', '.join(stale)}", file=sys.stderr)
        return 2
    pack, report = build(captures, stamp, args.after_ready, args.in_flight, args.module_kb_per_frame, args.max_pipelines)
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    target = out / f"WebGPUPrewarm-{pack['format']}.json"
    data = json.dumps(pack, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    target.write_bytes(data)
    size, how = compressed_size(data)
    report.update({"pack": str(target), "stamp": stamp, "raw_bytes": len(data), "compressed_bytes": size, "compression": how})
    if args.log:
        log = log_counts(Path(args.log))
        before = report["first_capture_calls_in_window_by_kind"]
        report["count_check"] = {"modules": {"capture": before.get("module", 0), "log": log["modules"]},
                                 "pipelines": {"capture": before.get("render", 0) + before.get("compute", 0), "log": log["pipelines"]},
                                 "log_saw_ready": log["saw_ready"]}
    print(json.dumps(report, indent=2))
    if report["missing_refs"]:
        print("prewarm_pack: references to objects the captures never created: " + ", ".join(report["missing_refs"]), file=sys.stderr)
        return 1
    return 0


def project_of(entries):
    """The project folder of a staged build: the first path segment of its game binary in the file list."""
    for e in entries:
        url = e.get("url") or ""
        if re.search(r"^[^/]+/Binaries/Wasm/[^/]+\.wasm$", url):
            return url.split("/")[0]
    raise SystemExit("prewarm_pack: no <Project>/Binaries/Wasm/*.wasm in wasm-cache.json")


def brotli_bytes(data: bytes):
    try:
        import brotli  # type: ignore
    except ImportError:
        return None
    return brotli.compress(data, quality=11)


def replace_file(path: Path, data: bytes):
    """Write through a temporary name and a rename, so a stage whose files are hard links to another stage leaves that one alone."""
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(path)


PACK = re.compile(r"^[^/]+/Content/WebGPUPrewarm-SF_[A-Z0-9_]+\.json$")


def read_stage(stage: Path):
    """The stage's listing (with the game binaries' code hashes), its manifest (None without one) and whether UAT packaged it
    with Brotli siblings (.br files beside the page and the game's files, other than a pack's own; -WasmNoBrotli leaves
    none)"""
    entries = with_code(stage, read_listing(stage))
    manifest_path = stage / "wasm-manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8")) if manifest_path.is_file() else None
    if manifest is not None and not isinstance(manifest, list):
        raise SystemExit(f"{manifest_path} is not a file list")
    with_brotli = any(not PACK.match(p.relative_to(stage).as_posix()[:-3]) for p in stage.rglob("*.br"))
    return entries, manifest, with_brotli


def fresh_sibling(path: Path) -> bool:
    """Whether path has a Brotli sibling not older than itself: the rule UAT, serve.py, deploy.py and check_stage.py share"""
    sibling = path.with_name(path.name + ".br")
    return sibling.exists() and sibling.stat().st_mtime >= path.stat().st_mtime


def write_sibling(path: Path, data: bytes, with_brotli: bool, vouched: bool, missing: list) -> int:
    """The Brotli sibling of a file whose bytes are now data, as the stage has them: in a stage packaged with Brotli one
    written from data as UAT writes it (where Brotli takes the file below 75 %), or, without the brotli module, the one there
    only where the caller vouches for it (else it goes and the file is named in missing); none in a stage without them. A
    sibling of other bytes never stays, since some hosts serve a .br in place of its file whatever its age (the .htaccess
    and nginx templates, the R2 worker). Returns the sibling's size, 0 for none."""
    sibling = path.with_name(path.name + ".br")
    compressed = brotli_bytes(data) if with_brotli else None
    if compressed is not None and len(compressed) < len(data) * 0.75:
        replace_file(sibling, compressed)
        return len(compressed)
    if with_brotli and compressed is None:
        if vouched:
            return sibling.stat().st_size
        missing.append(path.name)
    if sibling.exists():
        sibling.unlink()   # a hard link in a linked stage: the other stage keeps its file
    return 0


def write_list(stage: Path, name: str, entries, with_brotli: bool, missing: list):
    """One of the stage's file lists in UAT's one-entry-per-line form (an entry it did not change keeps its line) when it
    is missing or its text changed, and its Brotli sibling as UAT writes one (wasm-manifest.json's in a stage packaged with
    Brotli; none for wasm-cache.json, which UAT writes after its Brotli step). Without the brotli module the sibling stays
    only where the list did not change and the sibling is not older than it."""
    path = stage / name
    data = ("[\n" + ",\n".join("  " + json.dumps(e, ensure_ascii=False) for e in entries) + "\n]\n").encode("utf-8")
    same = path.is_file() and path.read_bytes() == data
    if not same:
        replace_file(path, data)
    write_sibling(path, data, with_brotli and name == "wasm-manifest.json", same and fresh_sibling(path), missing)


@contextmanager
def holding(stage: Path):
    """The stage's lock (stage_lock.py) for the with block, from before it reads the stage until after its last write:
    refused (exit 3, changing nothing) while another UAT command or web tool holds it. A folder that is no packaged stage
    (no wasm-cache.json) and has no lock file is refused first, so no lock file is made beside it; one with a
    lock file may be a stage another command is restaging (its lists, or the whole folder, gone for now), so its lock is
    tried, and the refusal names it"""
    lock = stage_lock.lock_path(stage)
    if not (lock is not None and lock.exists()) and not (
            stage.is_dir() and (stage / "wasm-cache.json").is_file()):
        read_listing(stage)   # refuses it: no wasm-cache.json
    with ExitStack() as held:
        try:
            held.enter_context(stage_lock.hold(stage))
        except stage_lock.StageLockError as refusal:
            print(f"prewarm_pack: {refusal}", file=sys.stderr)
            raise SystemExit(3) from None
        yield


def install(stage: Path, packs):
    """install_packs while this run holds the stage's lock (holding)"""
    with holding(stage):
        return install_packs(stage, packs)


def install_packs(stage: Path, packs):
    """Each pack into <Project>/Content/ of the staged build, and every pack the stage holds listed with its own bytes in
    both of its file lists: its size and sha1 in wasm-cache.json (the page's and the service worker's, which serves the
    file with that size) and in wasm-manifest.json (UAT lists every file it staged there, a pack too; the page and the
    engine take only its paths, check_stage.py checks its sizes and sha1s). Brotli siblings follow the stage
    (write_sibling); without the brotli module a stage packaged with them is still right, with fewer siblings, and install
    says which. The given packs are checked against the stage's stamp before anything is written, so a pack for another
    build leaves the stage as it was. Then wasm-cache.json goes first and is written last, as UAT's Package does: an install
    that stops part way leaves a stage without it, which the run step packages again, never lists naming the old pack.
    The caller holds the stage's lock (install)."""
    entries, manifest, with_brotli = read_stage(stage)
    project = project_of(entries)
    by_url = {e.get("url"): e for e in entries}
    listed = {e.get("url"): e for e in manifest if isinstance(e, dict)} if manifest is not None else {}
    given = {}
    for pack_path in packs:
        data = Path(pack_path).read_bytes()
        pack = json.loads(data)
        if tier_id(pack.get("tier")) not in FORMAT or pack.get("stamp") != stamp_of(entries, pack["tier"]):
            raise SystemExit(f"prewarm_pack: {pack_path} was made for another build than {stage} (stamp differs)")
        given[f"{project}/Content/WebGPUPrewarm-{pack['format']}.json"] = data
    held = {}
    for p in sorted((stage / project / "Content").glob("WebGPUPrewarm-*.json")):
        url = p.relative_to(stage).as_posix()
        if url not in given and PACK.match(url):
            held[url] = p.read_bytes()
    done, missing = [], []
    for name in ("wasm-cache.json", "wasm-cache.json.br"):   # the mark of a stage whose lists match its files goes first
        (stage / name).unlink(missing_ok=True)
    for url, data in list(given.items()) + list(held.items()):
        path = stage / url
        rewritten = not (path.is_file() and path.read_bytes() == data)
        if rewritten:
            replace_file(path, data)
        sha1 = hashlib.sha1(data).hexdigest()
        before = by_url.get(url) or {}
        vouched = (not rewritten and fresh_sibling(path) and before.get("sha1") == sha1
                   and before.get("br") == path.with_name(path.name + ".br").stat().st_size)
        entry = {"url": url, "size": len(data), "sha1": sha1, "br": write_sibling(path, data, with_brotli, vouched, missing)}
        if url in by_url:
            by_url[url].update(entry)
        else:
            entries.append(entry)
            by_url[url] = entry
        if manifest is not None:
            if url not in listed:   # UAT's entry (WasmPlatform.Automation.cs WriteManifest): a pack is never late nor a set's
                listed[url] = {"path": "/" + url, "url": url}
                manifest.append(listed[url])
            listed[url].update(size=len(data), sha1=sha1)
        if url in given:
            done.append(entry)
    if manifest is not None:
        write_list(stage, "wasm-manifest.json", manifest, with_brotli, missing)
    write_list(stage, "wasm-cache.json", entries, with_brotli, missing)   # last: the mark
    if missing:
        print(f"prewarm_pack: no brotli module ({sys.executable} -m pip install brotli), so {', '.join(missing)} "
              "went without a .br: hosts serve them uncompressed until install runs again with it", file=sys.stderr)
    return done


def stage_folder(args) -> Path:
    """The stage folder of an install or make, in one spelling (stage_lock.stage_path, as UAT names it, taken once) for the
    lock and for every read and write, so that a '..' after a link, or a short name of a folder a restage has removed for a
    moment, cannot make them two folders"""
    return Path(stage_lock.stage_path(args.stage))


def cmd_install(args):
    print(json.dumps(install(stage_folder(args), args.pack), indent=2))
    return 0


def cmd_make(args):
    stage = stage_folder(args)
    with holding(stage):   # the stage its loads capture is the one it installs into
        return make(args, stage)


def make(args, stage: Path):
    """cmd_make's work on the stage folder (stage_folder), while this run holds its lock"""
    import subprocess
    read_stage(stage)   # a stage install cannot read stops make before its loads
    work = Path(args.work).resolve() if args.work else stage.parent / (stage.name + "-prewarm")
    webrun = Path(__file__).resolve().parent / "webrun.py"
    entries = with_code(stage, read_listing(stage))
    packs = []
    skipped = []
    for tier in [tier_id(t.strip()) for t in args.tiers.split(",") if t.strip()] if args.tiers else stage_tiers(stage):
        if tier not in FORMAT:
            raise SystemExit(f"prewarm_pack: unknown tier {tier}")
        captures = []
        for n in range(args.loads):
            out = work / f"{tier}-{n + 1}"
            dest = out / "webgpu-capture.json"
            cmd = [sys.executable, str(webrun), "run", "--stage", str(stage), "--fixture", "boot", "--profile", "cold", "--out", str(out),
                   # forward is asked as mobile, its old name, which every page version reads (an older page ignores tier=forward)
                   "--query", f"tier={'mobile' if tier == 'forward' else tier}&prewarm=capture&prewarm_capture_s={args.capture_s}", "--pull", "logs/webgpu-capture.json", str(dest)]
            if args.args:
                cmd += ["--args", args.args]
            print("prewarm_pack: " + " ".join(cmd), flush=True)
            subprocess.run(cmd, check=False)
            if not dest.exists():
                raise SystemExit(f"prewarm_pack: load {n + 1} of tier {tier} wrote no capture (see {out})")
            captures.append(json.loads(dest.read_text(encoding="utf-8")))
        # the page starts another tier for ?tier= where this GPU falls short of the tier's requirements (wasm-tiers.json
        # "requirements", the WebGPU RHI's device checks): no pack for that tier from this GPU, the other tiers' packs still go
        # in, and make fails at the end, since a tier it was asked for got no pack (the stage keeps any older pack of that tier)
        ran = sorted({tier_id(c.get("tier")) for c in captures} - {None})
        if ran and ran != [tier]:
            print(f"prewarm_pack: the page started {', '.join(ran)} for ?tier={tier} on this GPU (the page's WEB_TIER line in the "
                  f"loads' console names why, such as a shortfall of the tier's requirements in wasm-tiers.json): no {tier} pack", flush=True)
            skipped.append(tier)
            continue
        stamp = stamp_of(entries, tier)
        if any(c.get("stamp") and c["stamp"] not in stamps_of_stage(stage, tier) for c in captures):
            raise SystemExit(f"prewarm_pack: a {tier} capture names another build than {stage}")
        pack, report = build(captures, stamp, args.after_ready, args.in_flight, args.module_kb_per_frame, args.max_pipelines)
        if report["missing_refs"]:
            raise SystemExit(f"prewarm_pack: {tier}: references to objects the captures never created: {report['missing_refs']}")
        target = work / f"WebGPUPrewarm-{pack['format']}.json"
        target.write_bytes(json.dumps(pack, separators=(",", ":"), ensure_ascii=False).encode("utf-8"))
        report["pack"] = str(target)
        print(json.dumps(report, indent=2), flush=True)
        packs.append(target)
    install(stage, packs)   # the folder the loads captured and the lock is held for
    if args.project_dir:
        keep = Path(args.project_dir) / "Build" / "Wasm" / "PipelinePrewarm"
        keep.mkdir(parents=True, exist_ok=True)
        for target in packs:
            (keep / target.name).write_bytes(target.read_bytes())
    print(f"prewarm_pack: {len(packs)} pack(s) installed in {stage}" + (f" and copied to {args.project_dir}" if args.project_dir else ""))
    if skipped:
        raise SystemExit(f"prewarm_pack: no pack for {', '.join(skipped)}: capture those tiers on a GPU that runs them")
    return 0


def selftest():
    def call(t, kind, i, desc=None, dup=False):
        c = {"t": t, "kind": kind, "id": i, "async": kind in PIPELINE_KINDS}
        if dup:
            c["dup"] = True
        else:
            c["desc"] = desc
        return c

    module = {"code": "@vertex fn main() {}"}
    layout = {"bindGroupLayouts": []}
    calls = [
        call(10, "module", "m0", module),
        call(11, "layout", "l1", layout),
        call(12, "render", "r2", {"layout": {"$": "l1"}, "vertex": {"module": {"$": "m0"}}, "fragment": {"module": {"$": "m0"}, "targets": [{"format": "rgba8unorm"}]}}),
        call(13, "render", "r3", {"layout": {"$": "l1"}, "vertex": {"module": {"$": "m0"}}, "depthStencil": {"depthWriteEnabled": True}}),
        call(14, "compute", "c4", {"layout": {"$": "l1"}, "compute": {"module": {"$": "m0"}}}),
        call(15, "module", "m0", dup=True),
        call(9000, "module", "m5", {"code": "late"}),
    ]
    capture = {"tier": "desktop", "canvas_format": "rgba8unorm", "marks": {"ready": 100}, "calls": calls}
    pack, report = build([capture], "s", after_ready=1.0)
    assert [p["id"] for p in pack["pipelines"]] == ["r3", "c4", "r2"], pack["pipelines"]
    assert [m["id"] for m in pack["modules"]] == ["m0"], pack["modules"]
    assert report["urgent_pipelines"] == 2 and not report["missing_refs"]
    merged, report2 = build([capture, dict(capture)], "s", after_ready=1.0)
    assert report2["unique"]["pipelines"] == 3 and report2["unique"]["modules"] == 1, report2
    entries = [{"url": "G/Binaries/Wasm/G.wasm", "sha1": "a"}, {"url": "G/Content/Paks/p.utoc", "sha1": "b"},
               {"url": "G/Content/ShaderArchive-G-SF_WEBGPU_SM5-SP_WEBGPU_SM5.ushaderbytecode", "sha1": "c"},
               {"url": "G/Content/ShaderArchive-G-SF_WEBGPU_ES3_1-SP_WEBGPU_ES3_1.ushaderbytecode", "sha1": "d"},
               {"url": "G/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json", "sha1": "e"}, {"url": "Engine/GlobalShaderCache-SP_WEBGPU_SM5.bin", "sha1": "f"}]
    assert len(stamp_files(entries, "desktop")) == 3, stamp_files(entries, "desktop")   # binary, library, global map: no tables
    assert len(stamp_files(entries, "mobile")) == 2, stamp_files(entries, "mobile")     # binary and the loose library: no tables
    inside = [e for e in entries if "-SF_WEBGPU_ES3_1-" not in e["url"]]
    assert len(stamp_files(inside, "mobile")) == 2, stamp_files(inside, "mobile")       # libraries in the containers: binary + tables
    coded = [dict(e, code="c0de") if e["url"].endswith(".wasm") else e for e in entries]
    assert stamp_files(coded, "desktop") == ["code c0de", "format SF_WEBGPU_SM5"], stamp_files(coded, "desktop")
    rebuilt = [dict(e, sha1="other") for e in coded]
    assert stamp_of(rebuilt, "desktop") == stamp_of(coded, "desktop"), "with a code hash, file bytes must not matter"
    assert stamp_of(coded, "mobile") != stamp_of(coded, "desktop")
    wasm = b"\0asm\x01\0\0\0" + bytes([10, 3, 1, 2, 3]) + bytes([11, 2, 9, 9])
    wasm_rebuilt = b"\0asm\x01\0\0\0" + bytes([10, 3, 1, 2, 3]) + bytes([11, 2, 8, 8])
    with tempfile.TemporaryDirectory() as tmp:
        a, b = Path(tmp) / "a.wasm", Path(tmp) / "b.wasm"
        a.write_bytes(wasm)
        b.write_bytes(wasm_rebuilt)
        assert code_hash(a) == code_hash(b), "the data section must not change the code hash"
        b.write_bytes(wasm.replace(bytes([10, 3, 1, 2, 3]), bytes([10, 3, 1, 2, 4])))
        assert code_hash(a) != code_hash(b), "a code change must change the code hash"
    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp)
        (stage / "G" / "Binaries" / "Wasm").mkdir(parents=True)
        (stage / "G" / "Binaries" / "Wasm" / "G.wasm").write_bytes(wasm)
        listing = [{"url": "G/Binaries/Wasm/G.wasm", "size": len(wasm), "sha1": "a", "br": 0}]
        (stage / "wasm-cache.json").write_text(json.dumps(listing), encoding="utf-8")
        both = stamps_of_stage(stage, "desktop")
        assert stamp_of(listing, "desktop") in both, "a capture on a stage without code hashes must be accepted"
        assert stamp_of(with_code(stage, [dict(e) for e in listing]), "desktop") in both
    recooked = [dict(e, sha1="z") if e["url"].endswith(".utoc") else e for e in entries]
    assert stamp_of(recooked, "desktop") == stamp_of(entries, "desktop"), "a content-only recook must keep the desktop stamp"
    shader_change = [dict(e, sha1="y") if "-SF_WEBGPU_SM5-" in e["url"] else e for e in entries]
    assert stamp_of(shader_change, "desktop") != stamp_of(entries, "desktop"), "a shader change must change the stamp"
    try:
        build([capture, dict(capture, tier="mobile")], "s")
        raise AssertionError("mixed tiers accepted")
    except ValueError:
        pass
    # the deferred tier: its own format, and the forward tier's names (SF_WEBGPU_ES3_1 is a prefix of SF_WEBGPU_ES3_1_DEFERRED)
    # never count for it, nor its for the forward tier
    deferred = entries + [{"url": "G/Content/ShaderArchive-G-SF_WEBGPU_ES3_1_DEFERRED-SP_WEBGPU_ES3_1_DEFERRED.ushaderbytecode", "sha1": "g"},
                          {"url": "Engine/GlobalShaderCache-SP_WEBGPU_ES3_1_DEFERRED.bin", "sha1": "h"}]
    assert {x.split()[1] for x in stamp_files(deferred, "deferred")} == {"a", "g", "h"}, stamp_files(deferred, "deferred")
    assert {x.split()[1] for x in stamp_files(deferred, "forward")} == {"a", "d"}, stamp_files(deferred, "forward")
    assert stamp_files(deferred, "mobile") == stamp_files(deferred, "forward"), "mobile is forward's old name"
    assert stamp_files([dict(e, code="c0de") if e["url"].endswith(".wasm") else e for e in deferred], "deferred") == ["code c0de", "format SF_WEBGPU_ES3_1_DEFERRED"]
    dpack, _ = build([dict(capture, tier="deferred")], "s", after_ready=1.0)
    assert dpack["format"] == "SF_WEBGPU_ES3_1_DEFERRED" and dpack["tier"] == "deferred", (dpack["format"], dpack["tier"])
    fpack, _ = build([dict(capture, tier="mobile"), dict(capture, tier="forward")], "s", after_ready=1.0)
    assert fpack["format"] == "SF_WEBGPU_ES3_1" and fpack["tier"] == "forward", "mobile and forward captures are one tier"
    try:
        build([dict(capture, tier="forward"), dict(capture, tier="deferred")], "s")
        raise AssertionError("forward and deferred captures mixed")
    except ValueError:
        pass
    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp)
        assert stage_tiers(stage) == ["forward"], "a stage without wasm-tiers.json is forward only"
        (stage / "wasm-tiers.json").write_text(json.dumps({"version": 1, "sm5": False, "deferred": True, "shaderPlatforms": ["ES3_1", "ES3_1_DEFERRED"]}))
        assert stage_tiers(stage) == ["forward", "deferred"], stage_tiers(stage)
        (stage / "wasm-tiers.json").write_text(json.dumps({"version": 1, "sm5": True, "deferred": True, "shaderPlatforms": ["ES3_1", "ES3_1_DEFERRED", "SM5"]}))
        assert stage_tiers(stage) == ["forward", "deferred", "desktop"], stage_tiers(stage)
    capped, report3 = build([capture], "s", after_ready=1.0, max_pipelines=2)
    assert [p["id"] for p in capped["pipelines"]] == ["r3", "c4"] and report3["pipelines_dropped_by_cap"] == 1, capped["pipelines"]
    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp) / "Wasm"   # its lock file goes beside it, inside the temporary folder
        (stage / "G" / "Content").mkdir(parents=True)
        listing = [{"url": "G/Binaries/Wasm/G.wasm", "size": 1, "sha1": "a", "br": 0}]
        (stage / "wasm-cache.json").write_text(json.dumps(listing), encoding="utf-8")
        real, _ = build([capture], stamp_of(listing, "desktop"), after_ready=1.0)
        pack_file = stage / "pack.json"
        pack_file.write_text(json.dumps(real), encoding="utf-8")
        entry = install(stage, [pack_file])[0]
        assert entry["url"] == "G/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json" and (stage / entry["url"]).exists()
        assert len(read_listing(stage)) == 2
        install(stage, [pack_file])
        assert len(read_listing(stage)) == 2, "a second install must replace the entry"
        assert not (stage / "wasm-manifest.json").exists(), "a stage without a manifest gets none"
    # A UAT stage: wasm-manifest.json names every file UAT staged outside the page and binaries, a pack too. install writes
    # the new pack's size and sha1 into both lists (adding the pack to a manifest that lacked it), keeps every other line,
    # lists an earlier install's pack with its own bytes (also one only wasm-cache.json named), and gives each file the
    # Brotli sibling the stage calls for: with the brotli module (or a stand-in where it is missing) one of its bytes;
    # without it none where the bytes changed, but one the stage vouches for kept unless it is older than its file; and
    # none in a stage packaged without them. A pack for another build leaves the stage as it was
    real_brotli = brotli_bytes
    try:
        import brotli  # type: ignore
        squeeze, unsqueeze = real_brotli, brotli.decompress
    except ImportError:   # a reversible stand-in, so every sibling path runs on every machine
        import zlib
        squeeze, unsqueeze = (lambda data: zlib.compress(data, 9)), zlib.decompress
    url, other, toc = ("G/Content/WebGPUPrewarm-SF_WEBGPU_SM5.json", "G/Content/WebGPUPrewarm-SF_WEBGPU_ES3_1.json",
                       "G/Content/Paks/pakchunk0-W\u00e4sm.utoc")   # UTF-8 as it is

    def uat_lines(entries):
        return "[\n" + ",\n".join("  " + json.dumps(e, ensure_ascii=False) for e in entries) + "\n]\n"

    def contents(stage):
        return {p: p.read_bytes() for p in stage.rglob("*") if p.is_file()}

    def run_install(stage, packs, module):
        import contextlib
        import io
        globals()["brotli_bytes"] = squeeze if module else (lambda data: None)
        said = io.StringIO()
        try:
            with contextlib.redirect_stderr(said):
                install(stage, packs)
        finally:
            globals()["brotli_bytes"] = real_brotli
        return said.getvalue()

    def uat_stage(stage, old_pack, with_br):
        """As UAT packages it: a container table, with old_pack an older desktop and forward pack, both lists, and with
        with_br its .br files. Then an earlier install's forward pack: its file, its sibling (it had the module) and its
        wasm-cache.json entry, but not wasm-manifest.json, which that install did not write"""
        (stage / "G" / "Content" / "Paks").mkdir(parents=True)
        (stage / toc).write_bytes(b"toc")
        listing = [{"url": "G/Binaries/Wasm/G.wasm", "size": 1, "sha1": "a", "br": 0}]
        manifest = [{"path": "/" + toc, "url": toc, "size": 3, "sha1": hashlib.sha1(b"toc").hexdigest()}]
        old = b'{"old":1}' * 300
        for u in (url, other) if old_pack else ():
            (stage / u).write_bytes(old)
            if with_br:
                (stage / (u + ".br")).write_bytes(squeeze(old))
            listing.append({"url": u, "size": len(old), "sha1": hashlib.sha1(old).hexdigest(), "br": len(squeeze(old)) if with_br else 0})
            manifest.append({"path": "/" + u, "url": u, "size": len(old), "sha1": hashlib.sha1(old).hexdigest()})
        (stage / "wasm-manifest.json").write_text(uat_lines(manifest), encoding="utf-8", newline="\n")
        if with_br:
            (stage / "index.html.br").write_bytes(b"page")
            (stage / "wasm-manifest.json.br").write_bytes(squeeze((stage / "wasm-manifest.json").read_bytes()))
        newer = b'{"older install":1}' * 100
        (stage / other).write_bytes(newer)
        (stage / (other + ".br")).write_bytes(squeeze(newer))
        entry = {"url": other, "size": len(newer), "sha1": hashlib.sha1(newer).hexdigest(), "br": len(squeeze(newer))}
        listing = [e for e in listing if e["url"] != other] + [entry]
        (stage / "wasm-cache.json").write_text(uat_lines(listing), encoding="utf-8", newline="\n")
        return listing, manifest

    for old_pack, with_br, module in ((True, True, True), (True, True, False), (False, True, True), (False, True, False),
                                      (True, False, True), (True, False, False)):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp) / "Wasm"
            listing, manifest = uat_stage(stage, old_pack, with_br)
            real, _ = build([capture], stamp_of(listing, "desktop"), after_ready=1.0)
            pack_file, other_build = stage / "pack.json", stage / "other.json"
            pack_file.write_text(json.dumps(real), encoding="utf-8")
            other_build.write_text(json.dumps(dict(real, stamp="another build")), encoding="utf-8")
            files = contents(stage)
            try:
                run_install(stage, [pack_file, other_build], module)
                raise AssertionError("a pack for another build was installed")
            except SystemExit:
                pass
            assert contents(stage) == files, "a refused install changed the stage"
            said = run_install(stage, [pack_file], module)
            assert ("pip install brotli" in said) == (with_br and not module), said
            text = (stage / "wasm-manifest.json").read_text(encoding="utf-8")
            listed, cached = json.loads(text), read_listing(stage)
            assert text.splitlines()[1] == "  " + json.dumps(manifest[0], ensure_ascii=False) + ",", "an entry install did not change keeps its line"
            assert (stage / url).read_bytes() == pack_file.read_bytes() and listed[-1]["path"] == "/" + listed[-1]["url"]
            for u in (url, other):
                data = (stage / u).read_bytes()
                want = {"size": len(data), "sha1": hashlib.sha1(data).hexdigest()}
                for name, lst in (("manifest", listed), ("cache", cached)):
                    assert [{k: e[k] for k in want} for e in lst if e["url"] == u] == [want], (u, name, lst)
            for name in (url, other, "wasm-manifest.json", "wasm-cache.json"):
                file, sibling = stage / name, stage / (name + ".br")
                content = file.read_bytes()
                shrinks = len(squeeze(content)) < len(content) * 0.75
                # the earlier install's pack keeps a sibling that holds its bytes, also without the module; nothing else does
                expect = with_br and shrinks and (module or name == other) and name != "wasm-cache.json"
                assert sibling.exists() == expect, f"{name}.br: expected {expect} ({old_pack}, {with_br}, {module})"
                if expect:
                    assert unsqueeze(sibling.read_bytes()) == content, f"{name}.br holds other bytes"
                for e in (e for e in cached if e["url"] == name):
                    assert e["br"] == (sibling.stat().st_size if expect else 0), e
            if with_br and module:   # a second install without the module keeps every sibling it cannot write again ...
                installed = contents(stage)
                assert "pip install brotli" not in run_install(stage, [pack_file], False)
                assert contents(stage) == installed, "a second install without the module changed the stage"
                stamp_ns = (stage / other).stat().st_mtime_ns   # ... but not one older than its file
                os.utime(stage / (other + ".br"), ns=(stamp_ns - 10 ** 9, stamp_ns - 10 ** 9))
                assert other.split("/")[-1] in run_install(stage, [pack_file], False)
                assert not (stage / (other + ".br")).exists() and [e["br"] for e in read_listing(stage) if e["url"] == other] == [0]
            if with_br and not module:   # a later install with it writes them
                run_install(stage, [pack_file], True)
                assert (stage / (url + ".br")).exists() and (stage / "wasm-manifest.json.br").exists()
    # wasm-cache.json marks a stage whose lists match its files (UAT's Package writes it last, and the run step packages a
    # stage without it): install removes it before its first change and writes it last, so one that stops part way leaves
    # no mark, and every command refuses a stage without it (staged again since its last package)
    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp) / "Wasm"
        listing, _ = uat_stage(stage, True, True)
        real, _ = build([capture], stamp_of(listing, "desktop"), after_ready=1.0)
        pack_file = stage / "pack.json"
        pack_file.write_text(json.dumps(real), encoding="utf-8")
        real_replace, order = replace_file, []

        def stopped(path, data):
            raise OSError(f"stopped before {path.name}")

        def recorded(path, data):
            order.append(path.name)
            real_replace(path, data)

        globals()["replace_file"] = stopped
        try:
            run_install(stage, [pack_file], True)
            raise AssertionError("the stopped install went on")
        except OSError:
            pass
        finally:
            globals()["replace_file"] = real_replace
        assert not (stage / "wasm-cache.json").exists(), "an install that stopped part way left the mark of a packaged stage"
        try:
            read_listing(stage)
            raise AssertionError("a stage without wasm-cache.json was read")
        except SystemExit as refusal:
            assert "package it first" in str(refusal), refusal
        (stage / "wasm-cache.json").write_text(uat_lines(listing), encoding="utf-8", newline="\n")   # packaged again
        globals()["replace_file"] = recorded
        try:
            run_install(stage, [pack_file], True)
        finally:
            globals()["replace_file"] = real_replace
        assert order[-1] == "wasm-cache.json" and "wasm-manifest.json" in order, order
    # One UAT command or web tool works on a stage at a time (stage_lock.py): while another process holds the stage's
    # lock, install is refused, names the lock file and changes nothing; once the process ends (killed here) install goes
    # on, and it lets the lock go when it is done
    import subprocess
    holder_code = ("import sys; sys.path.insert(0, sys.argv[1]); import stage_lock\n"
                   "with stage_lock.hold(sys.argv[2]):\n"
                   "    print('held', flush=True)\n"
                   "    sys.stdin.read()\n")

    def holder(stage):
        process = subprocess.Popen([sys.executable, "-I", "-B", "-c", holder_code, str(Path(__file__).resolve().parent), str(stage)],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        return process, process.stdout.readline().strip()

    with tempfile.TemporaryDirectory() as tmp:
        stage = Path(tmp) / "Wasm"
        listing, _ = uat_stage(stage, True, True)
        real, _ = build([capture], stamp_of(listing, "desktop"), after_ready=1.0)
        pack_file = stage / "pack.json"
        pack_file.write_text(json.dumps(real), encoding="utf-8")
        process, said = holder(stage)
        try:
            assert said == "held", said
            files = contents(stage)
            import contextlib
            import io
            told = io.StringIO()
            try:
                with contextlib.redirect_stderr(told):
                    install(stage, [pack_file])
                raise AssertionError("an install ran beside another writer")
            except SystemExit as refusal:
                assert refusal.code == 3 and "another UAT command or web tool" in told.getvalue() \
                    and "Wasm.lock is held" in told.getvalue(), (refusal.code, told.getvalue())
            assert contents(stage) == files, "an install refused for the lock changed the stage"
        finally:
            process.kill()
            process.wait()
        import time
        for _ in range(50):   # the lock goes as the killed process ends (on a network share, a moment later)
            try:
                run_install(stage, [pack_file], True)
                break
            except SystemExit:
                time.sleep(0.1)
        assert (stage / url).read_bytes() == pack_file.read_bytes(), "no install after the holder ended"
        process, said = holder(stage)   # the install let the lock go
        process.kill()
        process.wait()
        assert said == "held", said
    print("prewarm_pack selftest: ok")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack", help="captures to a pack")
    p.add_argument("capture", nargs="+", help="captures of one stage and tier")
    p.add_argument("--stage", required=True, help="the staged Wasm folder the captures ran on (its wasm-cache.json gives the stamp)")
    p.add_argument("--out", required=True, help="folder for WebGPUPrewarm-<shader format>.json")
    p.add_argument("--after-ready", type=float, default=8.0, help="also take what each load made this many seconds after ready")
    p.add_argument("--in-flight", type=int, default=16, help="pipelines compiling at once before the engine takes the device")
    p.add_argument("--module-kb-per-frame", type=int, default=128, help="WGSL kilobytes of shader modules created per page frame")
    p.add_argument("--log", help="the console log of the first capture's load, to compare counts with the RHI's own lines")
    p.add_argument("--max-pipelines", type=int, default=0, help="keep at most this many pipelines (the urgent ones first; 0: all)")
    i = sub.add_parser("install", help="put packs into a staged build (Content, Brotli sibling, wasm-cache.json, wasm-manifest.json)")
    i.add_argument("pack", nargs="+")
    i.add_argument("--stage", required=True)
    m = sub.add_parser("make", help="capture, pack and install for a staged build (needs a GPU and Chrome)")
    m.add_argument("--stage", required=True)
    m.add_argument("--tiers", default="", help="forward, deferred, desktop (default: the tiers of the stage's wasm-tiers.json)")
    m.add_argument("--loads", type=int, default=2, help="capture loads per tier, merged by content")
    m.add_argument("--capture-s", type=int, default=6, help="seconds after ready the capture is written (the boot fixture stops at 15)")
    m.add_argument("--after-ready", type=float, default=8.0)
    m.add_argument("--in-flight", type=int, default=16)
    m.add_argument("--module-kb-per-frame", type=int, default=128)
    m.add_argument("--max-pipelines", type=int, default=0)
    m.add_argument("--args", default="", help="UE arguments for the capture loads (a map, -nosound)")
    m.add_argument("--work", help="folder for the loads and packs (default: <stage>-prewarm next to the stage)")
    m.add_argument("--project-dir", help="also copy the packs to <project-dir>/Build/Wasm/PipelinePrewarm/")
    s = sub.add_parser("stamp", help="print a staged build's stamp for a tier")
    s.add_argument("stage")
    s.add_argument("tier", choices=sorted(list(FORMAT) + list(TIER_ALIAS)))
    sub.add_parser("selftest")
    args = parser.parse_args()
    if args.cmd == "selftest":
        return selftest()
    if args.cmd == "install":
        return cmd_install(args)
    if args.cmd == "make":
        return cmd_make(args)
    if args.cmd == "stamp":
        print(stamp_of(with_code(Path(args.stage), read_listing(Path(args.stage))), args.tier))
        return 0
    return cmd_pack(args)


if __name__ == "__main__":
    sys.exit(main())
