"""Update a staged web build's game module in place after a code-only rebuild, without restaging.

After `Build.bat <Game> Wasm <Config> -Project=...`, copies <Project>/Binaries/Wasm/*.wasm and *.js into the stage, drops
their now-stale .br siblings (serve.py would ignore an older .br anyway; a host would not), and rewrites their size and
sha1 in wasm-cache.json so the page's service worker fetches the new module instead of serving its cached copy. It reads
the staged game module's memory (its memory import or memory section, as UAT's IsMemory32 does) and rewrites the staged
index.html's ue-memory64 tag the way packaging writes it (lowered for a 32-bit memory, none for a 64-bit one), removing
index.html.br when it does; an entry's "memory" value (limits bound to the module's sha1) is rewritten for the new module.
Everything else in the stage (paks, shaders, page files) is left as it is: use a full stage for content, config or
template changes. One UAT command or web tool works on a stage at a time: this one holds the stage's lock
(stage_lock.py) from before it reads the stage until after its last write, and is refused while another holds it.

  python -I update_stage_binaries.py --project <ROOT>/Samples/Games/Lyra/Lyra.uproject --stage <STAGE>/Wasm

Only the stage's own configuration is updated: <Game>.js is Development, <Game>-Wasm-<Config>.js any other, and
built files of other configurations are ignored.

Exit 0 when the stage holds the build (updated or already current), 1 when the stage lacks one of the built files of its
configuration (stage and package it once first) or the build lacks one of the stage's, 2 when the stage folder has no
wasm-cache.json (package it first: a stage command removes it), 3 while another UAT command or web tool holds the
stage's lock (the message names the lock file).
selftest/update_stage_selftest.py covers it without an engine.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))   # stage_lock.py, beside this file (-I leaves its folder out)
import stage_lock  # noqa: E402


def sha1_of(path: str) -> str:
    digest = hashlib.sha1()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def config_of(name: str) -> str:
    match = re.search(r"-Wasm-([A-Za-z]+)\.", name)
    return match.group(1) if match else "Development"


# The tag packaging adds before </head> of the staged index.html when the game module's memory is 32-bit (a link with
# -WasmLowerMemory64): WasmPlatform.Automation.cs, where it stages index.html (IsMemory32). wasm-compat.js reads it to skip
# the Memory64 check, and wasm-loader.js to make a device profile's fixed memory 32-bit (wasm-profile.js applyMemory).
# selftest/update_stage_selftest.py checks that UAT writes this same text
MEMORY64_TAG = '<meta name="ue-memory64" content="lowered">\n'
UNCHECKED = "; index.html's ue-memory64 tag was NOT checked"


def memory_of(path: str):
    """The module's memory as WasmPlatform.Automation.cs IsMemory32 reads it (keep the two in step): the first memory import
    in the import section, else the first memory of the memory section; None where IsMemory32 is null (no memory before the
    code section, an import kind it does not know) or the file is cut short. A dict: index ("i32" or "i64": limits flag
    0x04), initial and maximum (64 KiB pages; maximum None when the limits have none), shared (flag 0x02) and source
    ("import" or "memory section")."""
    with open(path, "rb") as handle:   # buffered: the byte reads below cost no system call each
        def byte() -> int:
            read = handle.read(1)
            if not read:
                raise EOFError
            return read[0]

        def leb() -> int:
            value, shift = 0, 0
            while True:
                read = byte()
                value |= (read & 0x7F) << shift
                shift += 7
                if read < 0x80:
                    return value

        def skip(count: int) -> None:
            handle.seek(count, os.SEEK_CUR)

        def limits(source: str) -> dict:
            flags = byte()
            initial = leb()
            maximum = leb() if flags & 0x01 else None
            return {"index": "i32" if (flags & 0x04) == 0 else "i64", "initial": initial, "maximum": maximum,
                    "shared": bool(flags & 0x02), "source": source}

        try:
            if len(handle.read(8)) < 8:   # magic and version
                return None
            while True:
                first = handle.read(1)
                if not first:
                    return None
                section, size = first[0], leb()
                if section == 2:
                    for _ in range(leb()):
                        skip(leb())   # module name
                        skip(leb())   # field name
                        kind = byte()
                        if kind == 0:
                            leb()                          # function: type index
                        elif kind == 1:
                            byte()                         # table: element type, limits
                            table_flags = byte()
                            leb()
                            if table_flags & 1:
                                leb()
                        elif kind == 2:
                            return limits("import")        # memory
                        elif kind == 3:
                            skip(2)                        # global: type, mutability
                        elif kind == 4:
                            byte()                         # tag
                            leb()
                        else:
                            return None
                elif section == 5:
                    return limits("memory section") if leb() > 0 else None
                elif section >= 10 and section != 12:
                    return None   # code and data come after every memory declaration
                else:
                    skip(size)
        except EOFError:
            return None


def describe_memory(memory) -> str:
    if memory is None:
        return "memory not found before the code section"
    maximum = "no maximum" if memory["maximum"] is None else f"{memory['maximum']}"
    return (f"{memory['index']} {memory['initial']}/{maximum} pages{' shared' if memory['shared'] else ''}"
            f" ({memory['source']})")


def page_game_module(page: str, project_name: str, listed_wasm: list) -> str | None:
    """The .wasm (file name) of the game script the staged page loads, as wasm-loader.js picks it: ue-game names the game
    target, its script <Game>.js or <Game>-Wasm-<Config>.js; a page without ue-game uses the project's name. Packaging tags
    the page for the module of the staged game target's script, the same one"""
    found = re.search(r'<meta name="ue-game" content="([^"]*)">', page)
    game = found.group(1) if found and found.group(1) and not found.group(1).startswith("%") else project_name
    pattern = re.compile("^" + re.escape(game) + r"(?:-Wasm-[A-Za-z]+)?\.wasm$")
    return next((name for name in listed_wasm if pattern.match(name)), None)


def page_with_memory_tag(page: str, lowered: bool) -> str:
    """The page with the ue-memory64 tag as packaging leaves it for a module whose memory is 32-bit (lowered) or not:
    packaging puts MEMORY64_TAG right before </head> (on every </head>, as String.Replace does); the tag is taken out
    where packaging put it, then put back for a 32-bit memory"""
    page = page.replace(MEMORY64_TAG + "</head>", "</head>")
    return page.replace("</head>", MEMORY64_TAG + "</head>") if lowered else page


def write_text(path: str, text: str) -> None:
    temp = path + ".tmp"
    with open(temp, "w", encoding="utf-8", newline="") as handle:
        handle.write(text)
    # (the page keeps its mode, so a server running as another account can still read it)
    if os.path.exists(path):
        shutil.copymode(path, temp)
    os.replace(temp, path)


def write_cache_list(path: str, entries: list) -> None:
    """Same layout staging writes: one entry per line inside a JSON array."""
    temp = path + ".tmp"
    with open(temp, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("[\n")
        handle.write(",\n".join("  " + json.dumps(entry) for entry in entries))
        handle.write("\n]\n")
    os.replace(temp, path)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--project", required=True, help="the .uproject the stage was made from")
    parser.add_argument("--stage", required=True, help="the staged page folder (holds index.html and wasm-cache.json)")
    parser.add_argument("--force", action="store_true", help="copy even when the sha1 already matches")
    args = parser.parse_args(argv)

    stage = stage_lock.stage_path(args.stage)   # once: the spelling of the stage, its lock and every read and write
    # a folder that is no stage gets no lock file beside it; one with a lock file may be a stage another command is
    # restaging (its lists, or the whole folder, gone for now), so its lock is tried, and the refusal names it
    lock = stage_lock.lock_path(stage)
    if not (lock is not None and lock.exists()) and not (
            os.path.isfile(os.path.join(stage, "wasm-cache.json"))):
        return refuse_unpackaged(stage)
    try:
        with stage_lock.hold(stage):   # from before it reads the stage until after its last write
            return update(args, stage)
    except stage_lock.StageLockError as refusal:
        print(f"update_stage_binaries: {refusal}", file=sys.stderr)
        return 3


def refuse_unpackaged(stage: str) -> int:
    print(f"update_stage_binaries: no wasm-cache.json in {stage}: package it first (a stage command, or a package or "
          "prewarm_pack.py install that stopped part way, removes it), then run this again", file=sys.stderr)
    return 2


def update(args, stage: str) -> int:
    """main's work, while this run holds the stage's lock"""
    project_dir = os.path.dirname(os.path.abspath(args.project))
    project_name = os.path.splitext(os.path.basename(args.project))[0]
    built = os.path.join(project_dir, "Binaries", "Wasm")
    cache_path = os.path.join(stage, "wasm-cache.json")
    if not os.path.isfile(cache_path):
        return refuse_unpackaged(stage)
    with open(cache_path, encoding="utf-8") as handle:
        entries = json.load(handle)
    by_url = {entry.get("url"): entry for entry in entries}

    relative_dir = f"{project_name}/Binaries/Wasm"
    listed = [url.rsplit("/", 1)[1] for url in by_url
              if isinstance(url, str) and url.startswith(relative_dir + "/") and url.endswith((".wasm", ".js"))]
    if not listed:
        print(f"update_stage_binaries: the stage's wasm-cache.json lists nothing under {relative_dir} "
              "(stage and package it once)",
              file=sys.stderr)
        return 1
    # Binaries/Wasm can also hold other configurations' builds; only the stage's own configuration is updated
    configs = {config_of(name) for name in listed}
    names = sorted(name for name in os.listdir(built) if name.endswith((".wasm", ".js")) and config_of(name) in configs)
    # Check every built file before touching the stage, so a refusal never leaves new bytes under old sha1s
    missing = [f"{relative_dir}/{name}" for name in names if f"{relative_dir}/{name}" not in by_url]
    absent = [f"{relative_dir}/{name}" for name in sorted(listed) if name not in names]
    if missing or absent:
        for url in missing:
            print(f"update_stage_binaries: {url} is not in the stage's wasm-cache.json (stage and package it once)",
                  file=sys.stderr)
        for url in absent:
            print(f"update_stage_binaries: {url} is in the stage but was not built (build the stage's configuration)",
                  file=sys.stderr)
        return 1
    changed = 0
    for name in names:
        url = f"{relative_dir}/{name}"
        entry = by_url[url]
        source = os.path.join(built, name)
        target = os.path.join(stage, *url.split("/"))
        digest = sha1_of(source)
        if digest == entry.get("sha1") and not args.force:
            print(f"  unchanged {url}")
            continue
        shutil.copyfile(source, target)
        brotli = target + ".br"
        if os.path.exists(brotli):
            os.remove(brotli)
        entry["size"] = os.path.getsize(target)
        entry["sha1"] = digest
        entry.pop("br", None)   # the page shows progress against size when there is no compressed copy
        if name.endswith(".wasm") and "memory" in entry:
            # a module's memory limits bound to its sha1 ("ADDR INITIAL/MAXIMUM SHA1"), where a stage's list has them: the
            # old value names the old sha1, so it is rewritten for the new module (dropped when it has no maximum to name)
            memory = memory_of(target)
            if memory is not None and memory["maximum"] is not None:
                entry["memory"] = f"{memory['index']} {memory['initial']}/{memory['maximum']} {digest}"
            else:
                entry.pop("memory")
        changed += 1
        print(f"  updated   {url} ({entry['size']:,} bytes, sha1 {digest[:12]})")

    # The page's ue-memory64 tag follows the staged game module, as packaging wrote it for the module it staged. Checked on
    # every run, so a stage that an earlier version of this tool updated without it is put right too
    page_note = update_page(stage, project_name, relative_dir, listed)

    # "no restage needed" only where the page's tag was checked
    reload = "; reload the page" if page_note.startswith(UNCHECKED) else "; reload the page (no restage needed)"
    if changed:
        write_cache_list(cache_path, entries)
        for stale in (cache_path + ".br",):
            if os.path.exists(stale):
                os.remove(stale)
        print(f"update_stage_binaries: {changed} file(s) updated in {stage}{page_note}{reload}")
    elif page_note:
        print(f"update_stage_binaries: the stage already has this build{page_note}{reload}")
    else:
        print("update_stage_binaries: the stage already has this build")
    return 0


def update_page(stage: str, project_name: str, relative_dir: str, listed: list) -> str:
    """Rewrites the staged index.html's ue-memory64 tag for the staged game module when it is not the one packaging writes
    for it, and removes the index.html.br beside it (an older copy a host would serve). Returns what to add to the closing
    line: "" when the page was already right"""
    page_path = os.path.join(stage, "index.html")
    if not os.path.isfile(page_path):
        print(f"  no index.html in {stage}: no page tag to check")
        return ""
    with open(page_path, encoding="utf-8", newline="") as handle:
        page = handle.read()
    wasm = [name for name in listed if name.endswith(".wasm")]
    module = page_game_module(page, project_name, wasm) or (wasm[0] if len(wasm) == 1 else None)
    if module is None:
        print(f"  index.html names no game module that wasm-cache.json lists under {relative_dir}: its ue-memory64 tag "
              "was not checked")
        return UNCHECKED + " (no listed game module for its ue-game): restage if the link's Memory64 setting changed"
    memory = memory_of(os.path.join(stage, *relative_dir.split("/"), module))
    lowered = memory is not None and memory["index"] == "i32"   # IsMemory32 == true
    print(f"  memory    {relative_dir}/{module}: {describe_memory(memory)}")
    rewritten = page_with_memory_tag(page, lowered)
    if rewritten == page:
        return ""
    brotli = page_path + ".br"
    had_brotli = os.path.exists(brotli)
    if had_brotli:
        os.remove(brotli)   # first: a host must never pair the old compressed page with the new one
    write_text(page_path, rewritten)
    state = 'ue-memory64="lowered" (32-bit memory)' if lowered else "no ue-memory64 tag (64-bit memory)"
    print(f"  rewrote   index.html: {state}{'; removed its stale index.html.br' if had_brotli else ''}")
    return f"; index.html rewritten for it: {state}"


if __name__ == "__main__":
    sys.exit(main())
