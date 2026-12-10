"""Self-test of the harness's reads of a local server and of the test-program stages, with no browser.

  python inflight_selftest.py

serve.http_get (the one bounded request every probe uses) and run_page.read_status against fake servers: a whole answer,
one cut short, a body, a status line and headers that trickle in, a redirect to another origin, bodies that are not the
counts, a refused port and no time left. Then run_page.settle_poll (an unread count is busy) and its argument rules, serve.py's real /__ue/inflight and its probes (_hold, _serves_same_stage) against a redirect and a slow
peer, a malformed request line on serve.py, the page's ignored -ini: frame cap read from the build's own command line, and
webrun.py stage-program (target spelling, configuration names, the program record, refusals). Needs no browser, no GPU and no network.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import run_page  # noqa: E402  (adds the run core to sys.path)
import markers  # noqa: E402
import result_v1  # noqa: E402
import serve  # noqa: E402
import webrun  # noqa: E402

COUNTS = b'{"in_flight": 0, "started": 3, "ended": 3, "peak": 2}'


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Fake:
    """A one-behaviour HTTP server on a free port: each connection gets `answer(connection, fake)`."""

    def __init__(self, answer):
        self.answer, self.port = answer, free_port()
        self.sock = socket.create_server(("127.0.0.1", self.port))
        self.sock.settimeout(0.2)
        self.stop = threading.Event()
        threading.Thread(target=self._loop, daemon=True).start()

    def _loop(self):
        while not self.stop.is_set():
            try:
                connection, _ = self.sock.accept()
            except OSError:
                continue
            threading.Thread(target=self._one, args=(connection,), daemon=True).start()

    def _one(self, connection):
        try:
            connection.settimeout(5)
            connection.recv(4096)
            self.answer(connection, self)
        except OSError:
            pass
        finally:
            connection.close()

    def url(self, path="/__ue/inflight") -> str:
        return f"http://127.0.0.1:{self.port}{path}"

    def close(self):
        self.stop.set()
        self.sock.close()


def reply(body: bytes, status="200 OK", length: int | None = None, extra=""):
    def answer(connection, _):
        size = len(body) if length is None else length
        connection.sendall(f"HTTP/1.1 {status}\r\nContent-Type: application/json\r\nContent-Length: {size}\r\n{extra}"
                           f"Connection: close\r\n\r\n".encode() + body)
    return answer


def trickle(prefix: bytes, filler: bytes):
    def answer(connection, fake):
        for byte in prefix:
            connection.sendall(bytes([byte]))
        while not fake.stop.is_set():
            connection.sendall(filler)
            time.sleep(0.1)
    return answer


def main() -> int:
    bad: list[str] = []

    def check(name: str, ok: bool, detail=""):
        print(f"{'ok  ' if ok else 'FAIL'} {name}{': ' + str(detail) if detail != '' else ''}")
        if not ok:
            bad.append(name)

    def timed(call):
        began = time.monotonic()
        result = call()
        return result, time.monotonic() - began

    good = Fake(reply(COUNTS))
    target = Fake(reply(COUNTS))
    fakes = [good, target]

    # run_page.read_status (serve.http_get underneath)
    status = run_page.read_status(good.url(), 2.0)
    check("whole answer", status == json.loads(COUNTS), status)
    for name, answer in {
        "cut short": reply(COUNTS[:10], length=len(COUNTS)),
        "no Content-Length": lambda c, _: c.sendall(b"HTTP/1.1 200 OK\r\n\r\n" + COUNTS),
        "redirect to another origin": reply(b"", status="302 Found", extra=f"Location: {target.url()}\r\n"),
        "not found": reply(b"", status="404 Not Found"),
        "not JSON": reply(b"<html>"),
        "not the counts": reply(b'{"in_flight": "0", "started": 1, "ended": 1}'),
        "a list": reply(b"[0, 1, 1]"),
        "too long": reply(b" " * (run_page.STATUS_MAX_BYTES + 1) + COUNTS),
        "not HTTP": lambda c, _: c.sendall(b"SSH-2.0-OpenSSH\r\n\r\n"),
    }.items():
        fake = Fake(answer)
        fakes.append(fake)
        status, took = timed(lambda: run_page.read_status(fake.url(), 2.0))
        check(name, status is None and took < 2.5, status)
    for name, answer in (("slow body", trickle(b"HTTP/1.1 200 OK\r\nContent-Length: 100000\r\n\r\n", b" ")),
                         ("slow status line", trickle(b"", b"H")),
                         ("slow headers", trickle(b"HTTP/1.1 200 OK\r\n", b"X-Slow: 1\r\n"))):
        fake = Fake(answer)
        fakes.append(fake)
        status, took = timed(lambda: run_page.read_status(fake.url(), 1.0))
        check(f"{name}: stops at its 1 s limit", status is None and took < 1.3, f"{took:.2f} s")
    status = run_page.read_status(f"http://127.0.0.1:{free_port()}/__ue/inflight", 1.0)
    check("refused port", status is None, status)
    status = run_page.read_status(good.url(), 0.0)
    check("no time left", status is None, status)
    slow = fakes[-1]
    held, took = timed(lambda: serve._hold("127.0.0.1", slow.port))
    check("serve.py _hold: slow headers stop at 2 s", held is False and took < 2.3, f"{took:.2f} s")
    redirect = Fake(reply(b"", status="302 Found", extra=f"Location: {target.url('/index.html')}\r\n"))
    fakes.append(redirect)
    answer = serve.http_get(redirect.url("/index.html"), 1.0, method="HEAD")
    check("http_get follows no redirect (webrun's readiness probe)", answer is not None and answer[0] == 302, answer)

    # a 204 without Content-Length, and a server that keeps the connection open after a whole answer
    nobody = Fake(lambda c, _: c.sendall(b"HTTP/1.1 204 No Content\r\n\r\n"))
    keeps = Fake(lambda c, f: (c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: " + str(len(COUNTS)).encode() + b"\r\n\r\n"
                                         + COUNTS), f.stop.wait(5)))
    fakes += [nobody, keeps]
    answer = serve.http_get(nobody.url("/__ue/hold"), 1.0, 0)
    check("204 needs no Content-Length", answer == (204, b""), answer)
    status, took = timed(lambda: run_page.read_status(keeps.url(), 2.0))
    check("a whole answer ends the read without the server closing", status is not None and took < 0.5, f"{took:.2f} s")
    check("a bad URL is no answer, not an error", serve.http_get("http://[bad/x", 1.0) is None)

    # run_page: the settle wait has no log-only mode, and an unread count is busy
    busy, _ = run_page.settle_poll(None, (1, 1), 0)
    check("unread count is busy", busy is True)
    busy, activity = run_page.settle_poll({"in_flight": 2, "started": 5, "ended": 3, "peak": 2}, (1, 1), 4)
    check("responses in flight are busy", busy is True and activity == ((1, 1), 4, (5, 3)), activity)
    busy, _ = run_page.settle_poll({"in_flight": 0, "started": 5, "ended": 5, "peak": 2}, (1, 1), 4)
    check("nothing in flight is not busy", busy is False)
    temp_out = tempfile.mkdtemp()
    for argv in (["--settle-log", "x.jsonl"], ["--settle-status", "http://127.0.0.1:1/__ue/inflight"],
                 ["--settle-log", "x.jsonl", "--settle-status", "file:///x"]):
        try:
            run_page.main(["--url", "http://127.0.0.1:1/index.html", "--out", temp_out, *argv])
            refused = False
        except SystemExit as stop:
            refused = stop.code == 2
        check(f"run_page refuses {' '.join(argv)[:40]}", refused)

    # the page's own -ini: frame cap in Shipping (and in every Test and Shipping build without the UE-411285 fix), decided
    # from the build's own command line
    error = {"kind": "ignored_switch", "switch": "-ini:"}
    cap = "-log -UERunHarness -ini:Engine:[ConsoleVariables]:t.MaxFPS=60 -resx=1920"
    check("ignored -ini: marker read (parsed and as text)", markers.ignored_ini(error) and markers.ignored_ini(json.dumps(error)))
    check("another ignored switch is not -ini:", not markers.ignored_ini({"kind": "ignored_switch", "switch": "-ExecCmds"}))
    check("only the page's frame cap: a note", markers.page_frame_cap_only(cap) is True)
    check("the cap plus another -ini: stays an error",
          markers.page_frame_cap_only(cap + " -ini:Engine:[ConsoleVariables]:r.EyeAdaptation.MethodOverride=2") is False)
    check("a quoted -ini: is still an -ini:", markers.page_frame_cap_only(cap + ' "-ini:Game:[X]:Y=1"') is False)
    check("no -ini: at all, or no command line: an error",
          not markers.page_frame_cap_only("-log") and not markers.page_frame_cap_only(None))

    def console(command_line):
        return ('[ 4.369] log: UE_RUN ERROR {"kind": "ignored_switch", "switch": "-ini:"} t=3807\n'
                f"[ 4.386] log: UE_RUN CONFIG {json.dumps({'build': 'Shipping', 'command_line': command_line})}\n")
    def counted(text, page_args):
        return result_v1.counters(text, {"page_args": page_args} if page_args is not None else {}, markers.parse(text, None))
    count = counted(console(cap), "-log -UERunHarness")
    check("result.json: the page's cap alone is counted as a note",
          count["errors_reported"] == [] and count["page_switches_ignored"] == 1, count["errors_reported"])
    count = counted(console(cap + " -ini:Game:[X]:Y=1"), "-log")
    check("result.json: another -ini: stays a UE_RUN ERROR",
          len(count["errors_reported"]) == 1 and count["page_switches_ignored"] == 0)
    count = counted(console(cap), "-log -ini:Engine:[ConsoleVariables]:t.MaxFPS=60")
    check("result.json: the run's own cap token stays a UE_RUN ERROR", len(count["errors_reported"]) == 1)
    count = counted(console(cap), None)
    check("result.json: a run without the page (native) is not excused", len(count["errors_reported"]) == 1)
    two = console(cap + " -ini:Game:[X]:Y=1") + console(cap)
    flags = markers.excused_errors(markers.parse(two, None), "")
    check("each ignored -ini: is judged by its own boot's command line", flags == [False, True], flags)

    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp, "stage")
        root.mkdir()
        (root / "wasm-cache.json").write_bytes(b"{}")
        same, took = timed(lambda: serve._serves_same_stage("127.0.0.1", redirect.port, str(root)))
        check("same-stage probe refuses a redirect", same is False and took < 3, same)
        same, took = timed(lambda: serve._serves_same_stage("127.0.0.1", slow.port, str(root)))
        check("same-stage probe: slow headers stop within its 10 s", same is False and took < 10.5, f"{took:.1f} s")

        # serve.py itself
        port = free_port()
        server = subprocess.Popen([sys.executable, str(HERE.parent / "serve.py"), "--root", str(root), "--port", str(port)],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        try:
            status = None
            for _ in range(50):
                status = run_page.read_status(f"http://127.0.0.1:{port}/__ue/inflight", 1.0)
                if status is not None:
                    break
                time.sleep(0.1)
            check("serve.py /__ue/inflight", status is not None and status["in_flight"] == 0 and "peak" in status, status)
            check("serve.py same-stage probe on itself", serve._serves_same_stage("127.0.0.1", port, str(root)) is True)
            with socket.create_connection(("127.0.0.1", port), timeout=5) as raw:
                raw.sendall(b"hello\r\n\r\n")
                first = raw.recv(64)
        finally:
            server.terminate()
            err = server.communicate(timeout=10)[1].decode("utf-8", "replace")
        # a request line without a version is answered the HTTP/0.9 way (the error page, no status line)
        check("serve.py answers a malformed request line (400) and logs it without a traceback",
              len(first) > 0 and "code 400" in err and "Traceback" not in err, err.strip()[-160:])

        # webrun.py stage-program
        binaries = Path(temp, "Binaries")
        binaries.mkdir()
        for name in ("WasmSmoke.js", "WasmSmoke.wasm", "WasmSmoke-Wasm-Shipping.js", "WasmSmoke-Wasm-Shipping.wasm"):
            (binaries / name).write_bytes(b"// " + name.encode())
        out = Path(temp, "program")
        code = webrun.main(["stage-program", "--program", "wasmsmoke", "--binaries", str(binaries), "--out", str(out)])
        names = sorted(p.name for p in out.iterdir())
        check("stage-program keeps the target's spelling", code == 0 and "WasmSmoke.js" in names and "wasmsmoke.js" not in names
              and (out / "WasmSmoke" / "Content" / "Paks" / "test.bin").is_file(), names)
        page = (out / "index.html").read_text(encoding="utf-8")
        check("the page loads the built name and fails fast without it",
              'src="WasmSmoke.js" onerror=' in page and "/WasmSmoke/Content/Paks/test.bin" in page)
        check("run, stamp and result.json see the program",
              webrun.project_of(out) == "WasmSmoke" and webrun.game_binaries(out) == [out / "WasmSmoke.js"]
              and webrun.loaded_wasm(out)[0] == out / "WasmSmoke.wasm")
        shipping = Path(temp, "shipping")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--config", "Shipping", "--binaries", str(binaries),
                            "--out", str(shipping)])
        check("--config Shipping stages UBT's decorated name",
              code == 0 and webrun.loaded_wasm(shipping)[1] == ["Shipping"] and webrun.project_of(shipping) == "WasmSmoke")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(binaries)])
        check("--out equal to --binaries is refused", code == 2)
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(root)])
        check("a game stage as --out is refused", code == 2 and not (root / "index.html").exists())
        other = Path(temp, "other")
        other.mkdir()
        (other / "index.html").write_text("<p>mine</p>", encoding="utf-8")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(other)])
        check("a folder with its own page is refused",
              code == 2 and (other / "index.html").read_text(encoding="utf-8") == "<p>mine</p>")
        (out / "build-stamp.json").write_text("{}", encoding="utf-8")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(out)])
        check("an earlier program stage is restaged in place, its stamp dropped",
              code == 0 and not (out / "build-stamp.json").exists())
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--config", "Shipping", "--binaries", str(binaries),
                            "--out", str(out)])
        check("restaging another configuration drops the earlier binaries",
              code == 0 and not (out / "WasmSmoke.js").exists() and (out / "WasmSmoke-Wasm-Shipping.js").is_file()
              and webrun.loaded_wasm(out)[1] == ["Shipping"])
        # the program page splits ?args= by the game page's rule (wasm-loader.js splitArgs), checked on one table with Node
        mine = re.search(r"function splitArgs\(text\) \{.*?\n\}", page, re.S)
        node = os.environ.get("UE_NODE") or shutil.which("node")
        if node and mine:
            table = ['-log "-X=a b" -Y="c d" "" -Z', '-ini:A:[B]:C=1 "unbalanced']
            script = mine.group(0) + "\nconsole.log(JSON.stringify(" + json.dumps(table) + ".map(splitArgs)));"
            got = json.loads(subprocess.run([node, "-e", script], capture_output=True, text=True, timeout=30).stdout)
            check("the program page splits ?args= as the game page does",
                  got == [["-log", "-X=a b", "-Y=c d", "", "-Z"], ["-ini:A:[B]:C=1", "unbalanced"]], got)
        else:
            check("the program page has splitArgs (no Node here to run it)", bool(mine))
        # restaging another program drops the earlier one's files; an interrupted run's folder is untrusted but restageable
        for name in ("Other.js", "Other.wasm"):
            (binaries / name).write_bytes(b"// " + name.encode())
        mixed = Path(temp, "mixed")
        webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(mixed)])
        code = webrun.main(["stage-program", "--program", "Other", "--binaries", str(binaries), "--out", str(mixed)])
        check("restaging another program drops the earlier program's files",
              code == 0 and not (mixed / "WasmSmoke.js").exists()
              and not (mixed / "WasmSmoke" / "Content" / "Paks" / "test.bin").exists() and webrun.project_of(mixed) == "Other")
        (mixed / webrun.PROGRAM_STAGING).write_text("x", encoding="utf-8")
        (mixed / "index.html.partial").write_text("x", encoding="utf-8")
        check("a folder mid-restage is not trusted", webrun.program_stage(mixed) is None)
        code = webrun.main(["run", "--stage", str(mixed), "--fixture", "smoke", "--out", str(Path(temp, "never"))])
        check("webrun run refuses a stage that stage-program did not finish", code == 2)
        (root / webrun.PROGRAM_STAGING).write_text("x", encoding="utf-8")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(root)])
        check("a staging marker in a game stage does not open it to stage-program", code == 2 and not (root / "index.html").exists())
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--binaries", str(binaries), "--out", str(mixed)])
        check("an interrupted stage is restaged, its leftovers gone", code == 0 and webrun.project_of(mixed) == "WasmSmoke"
              and not (mixed / webrun.PROGRAM_STAGING).exists() and not (mixed / "index.html.partial").exists())
        (out / "wasm-manifest.json").write_text("[]", encoding="utf-8")
        check("a program record in a game stage is not trusted",
              webrun.program_stage(out) is None and webrun.project_of(out) != "WasmSmoke")
        code = webrun.main(["stage-program", "--program", "WasmSmoke", "--config", "Test", "--binaries", str(binaries),
                            "--out", str(Path(temp, "test"))])
        check("a configuration that was not built is refused", code == 2)
    for fake in fakes:
        fake.close()
    print(f"inflight_selftest: {'PASS' if not bad else 'FAIL: ' + ', '.join(bad)}")
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
