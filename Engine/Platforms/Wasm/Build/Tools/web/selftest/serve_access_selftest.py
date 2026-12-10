"""Self-test of serve.py's access check in a stage: what it serves and what it refuses, with the kill switch on and off.

  python serve_access_selftest.py [--serve <serve.py>]

Builds throwaway stages laid out as UAT stages them (index.html with ue-project and ue-game, wasm-manifest.json without
Binaries, the game's .js and .wasm in <Project>/Binaries/Wasm) and requests files with urllib: a Development and a Shipping
stage with wasm-cache.json replaced by the host's kill switch {"sw": "off"} (UE-412034: the game's files must be served),
the same stage with its normal wasm-cache.json (unchanged: only what it lists), and the files a stage never serves (a stray
file, a dotfile, a raw .br, a link out of the stage, a name outside <Project>/Binaries/Wasm). Needs no browser, no GPU and no
network. --serve runs another serve.py (an older one, to show what it refused).
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
PAGE = ('<!DOCTYPE html><html><head><meta charset="utf-8"><title>t</title><meta name="ue-project" content="{project}">'
        '<meta name="ue-game" content="{game}"></head><body></body></html>')


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


# requests go straight to the local test server, never through a proxy from the environment
_OPENER = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def get(port: int, path: str, host: str | None = None, br: bool = False) -> tuple[int, str | None]:
    request = urllib.request.Request(f"http://127.0.0.1:{port}/{path}")
    if host:
        request.add_header("Host", host)
    if br:
        request.add_header("Accept-Encoding", "br")
    try:
        with _OPENER.open(request, timeout=10) as response:
            response.read()
            return response.status, response.headers.get("Content-Encoding")
    except urllib.error.HTTPError as error:
        return error.code, None


def write(path: Path, data: bytes | str = b"x") -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data.encode() if isinstance(data, str) else data)


def make_stage(root: Path, config: str, kill_switch: bool, project: str = "Lyra", game: str = "LyraGame") -> None:
    suffix = "" if config == "Development" else f"-Wasm-{config}"
    write(root / "index.html", PAGE.format(project=project, game=game))
    write(root / "wasm-loader.js", "//")
    write(root / "sw.js", "//")
    write(root / "wasm-manifest.json", json.dumps([{"path": f"/{project}/Content/Paks/a.utoc", "url": f"{project}/Content/Paks/a.utoc",
                                                    "size": 1, "sha1": "0"}]))
    write(root / project / "Content/Paks/a.utoc")
    binaries = root / project / "Binaries/Wasm"
    write(binaries / f"{game}{suffix}.js", "// game")
    write(binaries / f"{game}{suffix}.wasm", b"\0asm\1\0\0\0")
    write(binaries / f"{game}{suffix}.wasm.br", b"br")
    os.utime(binaries / f"{game}{suffix}.wasm.br", (time.time() + 5, time.time() + 5))
    # never served: the receipt, a symbol map, a stray note, another script, a dotfile, a nested copy
    write(binaries / f"{game}.target", "{}")
    write(binaries / f"{game}{suffix}.js.symbols", "0:main")
    write(binaries / "notes.txt", "private")
    write(binaries / "Other.js", "//")
    write(binaries / f".{game}.js", "//")
    write(binaries / "old" / f"{game}{suffix}.js", "//")
    write(binaries / f"{game}-Wasm-.js", "//")
    write(binaries / f"{game}-Wasm-Ship" / "ping.js", "//")
    if not (binaries / f"{game}{suffix}.JS").exists():   # a case-sensitive file system: the upper-case name is a file of its own
        write(binaries / f"{game}{suffix}.JS", "//")
    write(root / project / "Saved" / f"{game}.js", "//")
    write(root / "Engine/Binaries/Wasm" / f"{game}.js", "//")
    write(root / "notes.log", "private")
    write(root / project / "notes.log", "private")   # where a ../ probe from Binaries would land: refused because of the rule
    if kill_switch:
        write(root / "wasm-cache.json", '{"sw": "off"}')
    else:
        write(root / "wasm-cache.json", json.dumps([{"url": f"{project}/Binaries/Wasm/{game}{suffix}.js", "size": 7, "sha1": "0", "br": 0},
                                                    {"url": f"{project}/Binaries/Wasm/{game}{suffix}.wasm", "size": 8, "sha1": "0", "br": 2},
                                                    {"url": f"{project}/Content/Paks/a.utoc", "size": 1, "sha1": "0", "br": 0}]))


class Server:
    def __init__(self, serve: Path, root: Path, *extra: str):
        # a port another process takes between free_port() and serve.py's bind: serve.py exits, and a new port is tried (a
        # connection counts only while this serve.py is still running, so it is never another process's server)
        for _ in range(3):
            self.port = free_port()
            self.proc = subprocess.Popen([sys.executable, "-I", str(serve), "--root", str(root), "--port", str(self.port), *extra],
                                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            for _ in range(100):
                if self.proc.poll() is not None:
                    break
                try:
                    with socket.create_connection(("127.0.0.1", self.port), timeout=0.2):
                        pass
                except OSError:
                    time.sleep(0.1)
                    continue
                if self.proc.poll() is None:
                    return
                break
            if self.proc.poll() is None:
                self.proc.terminate()
                self.proc.wait(10)
        raise SystemExit("serve_access_selftest: serve.py did not start")

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.proc.terminate()
        self.proc.wait(10)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--serve", type=Path, default=HERE.parent / "serve.py")
    args = parser.parse_args()
    failures: list[str] = []

    def expect(label: str, port: int, path: str, want: int, encoding: str | None = None, **kw) -> None:
        status, got_encoding = get(port, path, **kw)
        ok = status == want and (encoding is None or got_encoding == (None if encoding == "identity" else encoding))
        print(f"{'ok  ' if ok else 'FAIL'} {label}: GET /{path} -> {status}{' ' + got_encoding if got_encoding else ''} (want {want}{' ' + encoding if encoding else ''})")
        if not ok:
            failures.append(f"{label}: /{path}")

    def refused(label: str, port: int, game: str = "LyraGame", project: str = "Lyra", suffix: str = "") -> None:
        b = f"{project}/Binaries/Wasm"
        for path in (f"{b}/{game}.target", f"{b}/{game}{suffix}.js.symbols", f"{b}/notes.txt", f"{b}/Other.js",
                     f"{b}/.{game}.js", f"{b}/{game}{suffix}.wasm.br", f"{b}/old/{game}{suffix}.js", f"{project}/Saved/{game}.js",
                     f"Engine/Binaries/Wasm/{game}.js", "notes.log", f"{b}/../../notes.log", f"{b}/%2e{game}.js",
                     f"{b}/{game}{suffix}.JS", f"{b}/{game}-Wasm-.js", f"{b}/{game}-Wasm-Ship/ping.js"):
            expect(f"{label}: stray file refused", port, path, 404)

    with tempfile.TemporaryDirectory() as temp:
        outside = Path(temp, "outside.js")
        write(outside, "secret")
        for config in ("Development", "Shipping"):
            suffix = "" if config == "Development" else f"-Wasm-{config}"
            for kill_switch in (True, False):
                label = f"{config} {'kill switch' if kill_switch else 'normal'}"
                root = Path(temp, f"{config}-{kill_switch}")
                make_stage(root, config, kill_switch)
                with Server(args.serve, root) as server:
                    p = server.port
                    expect(f"{label}: page", p, "index.html", 200)
                    expect(f"{label}: manifest data file", p, "Lyra/Content/Paks/a.utoc", 200)
                    expect(f"{label}: game script", p, f"Lyra/Binaries/Wasm/LyraGame{suffix}.js", 200)
                    expect(f"{label}: game module (br)", p, f"Lyra/Binaries/Wasm/LyraGame{suffix}.wasm", 200, "br", br=True)
                    expect(f"{label}: game module (raw)", p, f"Lyra/Binaries/Wasm/LyraGame{suffix}.wasm", 200, "identity")
                    expect(f"{label}: another Host refused", p, f"Lyra/Binaries/Wasm/LyraGame{suffix}.js", 403, host="evil.example")
                    # the other configuration's name: listed nowhere in a normal stage; a kill-switch stage takes the page's names
                    other = "-Wasm-Shipping" if config == "Development" else ""
                    write(root / f"Lyra/Binaries/Wasm/LyraGame{other}.js", "//")
                    expect(f"{label}: the other config's script", p, f"Lyra/Binaries/Wasm/LyraGame{other}.js", 200 if kill_switch else 404)
                    refused(label, p, suffix=suffix)
                    # a link in Binaries with the game's name that leads out of the stage
                    link = root / "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js"
                    try:
                        link.symlink_to(outside)
                    except (OSError, NotImplementedError):
                        print(f"skip {label}: no symlinks here")
                    else:
                        expect(f"{label}: link out of the stage refused", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js", 404)

        # the kill switch turned on and off while the server runs: read again from wasm-cache.json
        root = Path(temp, "toggle")
        make_stage(root, "Shipping", False)
        write(root / "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js", "//")   # in the stage, listed nowhere
        with Server(args.serve, root) as server:
            p = server.port
            expect("toggle normal: unlisted script refused", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js", 404)
            normal = (root / "wasm-cache.json").read_bytes()
            write(root / "wasm-cache.json", '{"sw": "off"}')
            expect("toggle on: game script", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Shipping.js", 200)
            expect("toggle on: the script listed nowhere is served now", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js", 200)
            write(root / "wasm-cache.json", normal + b"\n")
            expect("toggle off again: unlisted script refused", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Test.js", 404)
            expect("toggle off again: listed script", p, "Lyra/Binaries/Wasm/LyraGame-Wasm-Shipping.js", 200)

        # page names the stage does not take: none (unfilled template), a path, a dot name; and no ue-game (the project's name)
        cases = (("%UE_PROJECT%", "%UE_GAME%", "LyraGame", 404), ("../Lyra", "LyraGame", "LyraGame", 404),
                 (".Lyra", "LyraGame", "LyraGame", 404), ("Lyra", "../LyraGame", "Lyra", 200), ("Lyra", "%UE_GAME%", "Lyra", 200))
        for index, (project, game, file_game, want) in enumerate(cases):
            root = Path(temp, f"names{index}")
            make_stage(root, "Development", True, game=file_game)
            write(root / "index.html", PAGE.format(project=project, game=game))
            with Server(args.serve, root) as server:
                expect(f"page names ue-project={project!r} ue-game={game!r}", server.port, f"Lyra/Binaries/Wasm/{file_game}.js", want)

        # the page's tags as a browser reads them: content before name, single quotes, no quotes, upper case
        root = Path(temp, "metaorder")
        make_stage(root, "Development", True)
        write(root / "index.html", "<!DOCTYPE html><html><head><meta content=\"Lyra\" name=\"ue-project\"><META NAME=ue-game CONTENT='LyraGame'></head></html>")
        with Server(args.serve, root) as server:
            expect("page tags in another order and quoting: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)

        # a character reference in a value is decoded, as a browser reads it
        root = Path(temp, "metaref")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><meta name=\"ue-project\" content=\"Ly&#114;a\"><meta name=\"ue-game\" content=\"Lyra&#x47;ame\"></head></html>")
        with Server(args.serve, root) as server:
            expect("character references in the page's values: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
            expect("a newline after the game script's name refused", server.port, "Lyra/Binaries/Wasm/LyraGame.js%0A", 404)

        # a <meta> in a comment or a script is not the page's; a project and game named in another script than Latin
        root = Path(temp, "metafake")
        make_stage(root, "Development", True)
        write(root / "index.html", "<!DOCTYPE html><html><head><!-- <meta name=\"ue-project\" content=\"Other\"> -->"
              "<script>var s = '<meta name=\"ue-game\" content=\"Other\">';</script>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        write(root / "Other/Binaries/Wasm/Other.js", "//")
        with Server(args.serve, root) as server:
            expect("a <meta> in a comment or script is not read: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
            expect("a <meta> in a comment or script is not read: its project refused", server.port, "Other/Binaries/Wasm/Other.js", 404)
        root = Path(temp, "metaattr")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><link rel=\"x\" title='<meta name=\"ue-project\" content=\"Other\">'>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        with Server(args.serve, root) as server:
            expect("a <meta> in another tag's attribute is not read: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
        # the inert elements are a stack: a </template> inside a <textarea> does not end the textarea, and a <noscript> inside a
        # <template> is closed before the template is
        root = Path(temp, "metastack")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><textarea></template><meta name=\"ue-project\" content=\"Other\"></textarea>"
              "<template><noscript><meta name=\"ue-game\" content=\"Other\"></noscript><meta name=\"ue-game\" content=\"Other\"></template>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        write(root / "Other/Binaries/Wasm/Other.js", "//")
        with Server(args.serve, root) as server:
            expect("a </template> in a <textarea> and nested inert elements: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
            expect("a </template> in a <textarea> and nested inert elements: the fake project refused", server.port, "Other/Binaries/Wasm/Other.js", 404)

        # a <script> inside a <textarea> is the textarea's text: the page's tags after it are still read
        root = Path(temp, "metatextscript")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><textarea><script>var a = 1;</textarea>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        with Server(args.serve, root) as server:
            expect("a <script> inside a <textarea>: the page's tags after it are read: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)

        # a self-closing <template/> still opens a template (as a browser reads it); a wasm-cache.json object that names files is no
        # kill switch: no fallback
        root = Path(temp, "metaselfclose")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><template/><meta name=\"ue-project\" content=\"Other\"></template>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        with Server(args.serve, root) as server:
            expect("a self-closing <template/> opens a template: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
        root = Path(temp, "metaselfscript")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><script/>var s = '<meta name=\"ue-project\" content=\"Other\">';</script>"
              "<noscript><meta name=\"ue-game\" content=\"Other\"></noscript>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        with Server(args.serve, root) as server:
            expect("a self-closing <script/> and a <noscript> hold text: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
        root = Path(temp, "cacheswobject")
        make_stage(root, "Development", True)
        write(root / "wasm-cache.json", '{"sw": [{"url": "Lyra/Content/Paks/a.utoc", "size": 1, "sha1": "0"}]}')
        with Server(args.serve, root) as server:
            expect("a wasm-cache.json object with files under sw: no binary fallback", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 404)
        root = Path(temp, "cacheobject")
        make_stage(root, "Development", True)
        write(root / "wasm-cache.json", '{"files": [{"url": "Lyra/Content/Paks/a.utoc", "size": 1, "sha1": "0"}]}')
        with Server(args.serve, root) as server:
            expect("a wasm-cache.json object that names files: no binary fallback", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 404)

        # a <meta> in a nested template is not the page's; a first ue-project tag with no content names no project
        root = Path(temp, "metatemplate")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><template><template></template><meta name=\"ue-project\" content=\"Other\"></template>"
              "<meta name=\"ue-project\" content=\"Lyra\"><meta name=\"ue-game\" content=\"LyraGame\"></head></html>")
        write(root / "Other/Binaries/Wasm/Other.js", "//")
        with Server(args.serve, root) as server:
            expect("a <meta> in a nested template is not read: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)
            expect("a <meta> in a nested template is not read: its project refused", server.port, "Other/Binaries/Wasm/Other.js", 404)
        root = Path(temp, "metanocontent")
        make_stage(root, "Development", True)
        write(root / "index.html", "<html><head><meta name=\"ue-project\"><meta name=\"ue-project\" content=\"Lyra\"></head></html>")
        with Server(args.serve, root) as server:
            expect("a first ue-project tag with no content: no fallback", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 404)
        root = Path(temp, "metamark")
        make_stage(root, "Development", True, project="Jeú", game="JeúGame")
        with Server(args.serve, root) as server:
            expect("a name with a combining mark: game script", server.port, "Jeu%CC%81/Binaries/Wasm/Jeu%CC%81Game.js", 200)

        # --immutable: the game's script served by its fixed name with the data cache off is not cached for a year; listed files are
        for kill_switch in (True, False):
            root = Path(temp, f"immutable-{kill_switch}")
            make_stage(root, "Development", kill_switch)
            with Server(args.serve, root, "--immutable") as server:
                request = urllib.request.Request(f"http://127.0.0.1:{server.port}/Lyra/Binaries/Wasm/LyraGame.js")
                try:
                    with _OPENER.open(request, timeout=10) as response:
                        response.read()
                        control = response.headers.get("Cache-Control", "")
                except urllib.error.HTTPError as error:   # (an older serve.py that refuses the script: a failed check, not a crash)
                    control = f"HTTP {error.code}"
                want = "no-cache"   # (listed or not: the script's URL is a fixed name that names no build)
                ok = control == want
                label = f"--immutable, {'data cache off' if kill_switch else 'listed'}: game script Cache-Control {control!r} (want {want!r})"
                print(f"{'ok  ' if ok else 'FAIL'} {label}")
                if not ok:
                    failures.append(label)
        root = Path(temp, "metaunicode")
        make_stage(root, "Development", True, project="Jeu\u00c9t\u00e9", game="Jeu\u00c9t\u00e9Game")
        with Server(args.serve, root) as server:
            expect("a project and game with non-ASCII letters: game script", server.port, "Jeu%C3%89t%C3%A9/Binaries/Wasm/Jeu%C3%89t%C3%A9Game.js", 200)

        # no wasm-manifest.json (not a stage the page can run): nothing beyond the lists
        root = Path(temp, "nomanifest")
        make_stage(root, "Development", True)
        (root / "wasm-manifest.json").unlink()
        with Server(args.serve, root) as server:
            expect("kill switch without wasm-manifest.json", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 404)

        # an empty wasm-cache.json list ([]) lists no files: the game's script and module are served as with the kill switch
        root = Path(temp, "emptylist")
        make_stage(root, "Development", True)
        write(root / "wasm-cache.json", "[]")
        with Server(args.serve, root) as server:
            expect("empty wasm-cache.json list: game script", server.port, "Lyra/Binaries/Wasm/LyraGame.js", 200)

        # a second launch reuses a running server of the same stage (--port-tries), never one whose data cache is off: its game
        # binaries are checked by no sha1, so another build's server would hand the page its own binaries
        spec = importlib.util.spec_from_file_location("serve_under_test", args.serve)
        serve = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(serve)
        for kill_switch in (False, True):
            root = Path(temp, f"reuse-{kill_switch}")
            make_stage(root, "Development", kill_switch)
            with Server(args.serve, root) as server:
                same = serve._serves_same_stage("127.0.0.1", server.port, str(root))
                ok = same is (not kill_switch)
                label = f"reuse of a running server, {'data cache off' if kill_switch else 'normal'}: {same} (want {not kill_switch})"
                print(f"{'ok  ' if ok else 'FAIL'} {label}")
                if not ok:
                    failures.append(label)

        # --serve-any-file: unchanged (every file but dotfiles and raw .br files)
        root = Path(temp, "any")
        make_stage(root, "Development", True)
        with Server(args.serve, root, "--serve-any-file") as server:
            expect("--serve-any-file: stray file", server.port, "Lyra/Binaries/Wasm/notes.txt", 200)
            expect("--serve-any-file: dotfile refused", server.port, "Lyra/Binaries/Wasm/.LyraGame.js", 404)

    print(f"serve_access_selftest: {'PASS' if not failures else f'{len(failures)} FAILED'} ({args.serve})")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
