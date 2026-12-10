"""Self-test of serve.py's Content-Type for the image and font files that a project can brand a page with, and the web app
manifest.

  python mime_selftest.py

Serves a throwaway folder with serve.py and reads the Content-Type of each file with a HEAD request. Browsers do not sniff an
SVG, so a splash or favicon of that type needs image/svg+xml. Needs no browser, no GPU and no network.
"""

from __future__ import annotations

import socket
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
SERVE = HERE.parent / "serve.py"
EXPECTED = {
    "splash.svg": "image/svg+xml",
    "favicon.ico": "image/x-icon",
    "manifest.webmanifest": "application/manifest+json",
    "a.gif": "image/gif",
    "a.webp": "image/webp",
    "a.jpeg": "image/jpeg",
    "a.png": "image/png",
    "a.woff2": "font/woff2",
    "a.bin": "application/octet-stream",
}


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def main() -> int:
    bad: list[str] = []
    with tempfile.TemporaryDirectory(prefix="ue59-mime-selftest-") as folder:
        for name in EXPECTED:
            (Path(folder) / name).write_bytes(b"x")
        port = free_port()
        server = subprocess.Popen([sys.executable, str(SERVE), "--root", folder, "--port", str(port)],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        try:
            for name, want in EXPECTED.items():
                got = None
                for _ in range(50):
                    try:
                        request = urllib.request.Request(f"http://127.0.0.1:{port}/{name}", method="HEAD")
                        with urllib.request.urlopen(request, timeout=5) as reply:
                            got = reply.headers.get("Content-Type")
                        break
                    except OSError:
                        time.sleep(0.1)
                if got is None or got.split(";")[0].strip() != want:
                    bad.append(f"{name}: Content-Type {got!r}, want {want!r}")
        finally:
            server.terminate()
            server.wait(timeout=10)
    for line in bad:
        print(f"FAIL {line}")
    print(f"mime_selftest: {len(EXPECTED) - len(bad)} passed, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
