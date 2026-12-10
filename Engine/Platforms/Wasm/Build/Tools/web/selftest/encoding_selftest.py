"""Exercise serve.py's Brotli negotiation over HTTP, without an engine or browser.

Run with: python encoding_selftest.py
"""

from __future__ import annotations

import functools
from contextlib import closing
import http.client
import os
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import serve


def main() -> int:
    failures = []
    raw = b"wasm encoding fixture"
    compressed = bytes.fromhex("0b0a807761736d20656e636f64696e67206669787475726503")
    cases = [
        ("explicit Brotli", "br", "br"),
        ("ordinary browser", "gzip, deflate, br", "br"),
        ("Brotli refused", "gzip, br;q=0", None),
        ("zero decimal quality", "br;q=0.000", None),
        ("positive quality", "br;q=0.5", "br"),
        ("uppercase weight", "br;Q=0", None),
        ("invalid quality", "br;q=NaN", None),
        ("quality above one", "br;q=2", None),
        ("negative quality", "br;q=-1", None),
        ("case-insensitive coding", "BR", "br"),
        ("unrelated coding", "zebra", None),
        ("identity only", "identity", None),
        ("empty field", "", None),
        ("no field", None, None),
        ("wildcard", "*;q=0.5", "br"),
        ("explicit refusal beats wildcard", "*;q=1, br;q=0", None),
        ("explicit acceptance beats wildcard", "*;q=0, br;q=1", "br"),
        ("wildcard refused", "*;q=0", None),
        ("Brotli in a second field", ["gzip", "br"], "br"),
        ("refusal in a second field", ["*;q=0.5", "br;q=0"], None),
        ("overlong field", "gzip," * 1000 + "br", None),
        ("refusal not overridden by a repeat", "br;q=0, br", None),
        ("refusal not overridden by a second q", "br;q=0;q=1", None),
    ]
    with tempfile.TemporaryDirectory(prefix="ue59-encoding-selftest-") as folder:
        root = Path(folder)
        source = root / "game.wasm"
        sibling = root / "game.wasm.br"
        source.write_bytes(raw)
        sibling.write_bytes(compressed)
        stamp = source.stat().st_mtime
        os.utime(sibling, (stamp + 2, stamp + 2))
        factory = functools.partial(serve.Handler, directory=folder)
        with serve.StageServer(("127.0.0.1", 0), factory) as server:
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()

            def request(encoding, method="GET", extra=None, vary=False):
                headers = dict(extra or {})
                with closing(http.client.HTTPConnection(*server.server_address, timeout=5)) as connection:
                    connection.putrequest(method, "/game.wasm", skip_accept_encoding=True)
                    if encoding is not None:
                        for value in encoding if isinstance(encoding, list) else [encoding]:
                            connection.putheader("Accept-Encoding", value)
                    for key, value in headers.items():
                        connection.putheader(key, value)
                    connection.endheaders()
                    response = connection.getresponse()
                    answer = response.status, response.getheader("Content-Encoding"), response.read()
                    return (*answer, response.getheader("Vary")) if vary else answer

            def check(name, actual, expected):
                if actual != expected:
                    failures.append(name)
                    print(f"FAIL {name}: {actual!r}, expected {expected!r}")
                else:
                    print(f"PASS {name}")

            try:
                for name, header, encoding in cases:
                    check(name, request(header), (200, encoding, compressed if encoding else raw))
                check("HEAD respects refusal", request("br;q=0", "HEAD"), (200, None, b""))
                check("refused answer varies", request("br;q=0", vary=True), (200, None, raw, "Accept-Encoding"))
                check("ranges keep raw bytes", request("br", extra={"Range": "bytes=2-7"}), (206, None, raw[2:8]))
                os.utime(sibling, (stamp - 2, stamp - 2))
                check("stale Brotli sibling ignored", request("br", vary=True), (200, None, raw, None))
                sibling.unlink()
                check("missing Brotli sibling ignored", request("br"), (200, None, raw))
            finally:
                server.shutdown()
                thread.join(timeout=5)
    print(f"encoding_selftest: {len(cases) + 5 - len(failures)} passed, {len(failures)} failed")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
