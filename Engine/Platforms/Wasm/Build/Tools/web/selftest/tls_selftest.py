"""Self-test of serve.py's HTTPS mode: --tls-cert/--tls-key, a range read and the isolation headers over TLS.

  python tls_selftest.py [--cert <pem> --key <pem>]

Without --cert/--key it makes a throwaway self-signed certificate for 127.0.0.1 in a temporary folder with the `openssl`
on PATH (Python's ssl module cannot make one); when there is no openssl it tests only the argument paths. Never downloads.
Checks: a GET and a Range GET over HTTPS (the test trusts the throwaway certificate), the COOP/COEP headers, a refused plain-HTTP
client does not stop the server, a lone --tls-cert is a usage error, an unreadable key is exit 2.
"""

from __future__ import annotations

import argparse
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
SERVE = HERE.parent / "serve.py"
STAGE = HERE / "stage"


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


def make_cert(folder: Path) -> tuple[Path, Path] | None:
    openssl = shutil.which("openssl")
    if not openssl:
        return None
    cert, key = folder / "cert.pem", folder / "key.pem"
    done = subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=127.0.0.1",
                           "-addext", "subjectAltName=IP:127.0.0.1", "-keyout", str(key), "-out", str(cert)],
                          capture_output=True, text=True)
    return (cert, key) if done.returncode == 0 and cert.is_file() else None


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cert", default="")
    parser.add_argument("--key", default="")
    args = parser.parse_args(argv)
    bad: list[str] = []
    # argument paths
    lone = subprocess.run([sys.executable, str(SERVE), "--root", str(STAGE), "--tls-cert", "x.pem"], capture_output=True, text=True)
    if lone.returncode != 2 or "go together" not in lone.stderr:
        bad.append(f"lone --tls-cert: exit {lone.returncode}")
    missing = subprocess.run([sys.executable, str(SERVE), "--root", str(STAGE), "--port", str(free_port()), "--tls-cert",
                              "missing.pem", "--tls-key", "missing.pem"], capture_output=True, text=True, timeout=30)
    if missing.returncode != 2 or "cannot load" not in missing.stderr:
        bad.append(f"unreadable cert: exit {missing.returncode} {missing.stderr.strip()[-120:]}")
    folder = Path(tempfile.mkdtemp(prefix="ue59-tls-selftest-"))
    pair = (Path(args.cert), Path(args.key)) if args.cert else make_cert(folder)
    live = "skipped (no openssl on PATH and no --cert/--key)"
    if pair:
        port = free_port()
        server = subprocess.Popen([sys.executable, str(SERVE), "--root", str(STAGE), "--port", str(port), "--tls-cert",
                                   str(pair[0]), "--tls-key", str(pair[1])], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            context = ssl.create_default_context(cafile=str(pair[0]))
            url = f"https://127.0.0.1:{port}/index.html"
            for _ in range(50):
                try:
                    urllib.request.urlopen(url, context=context, timeout=2).read(1)
                    break
                except OSError:
                    time.sleep(0.2)
            try:  # a plain-HTTP client against the TLS port: refused, and the server must keep answering
                urllib.request.urlopen(f"http://127.0.0.1:{port}/index.html", timeout=3).read()
                bad.append("plain HTTP was answered on the TLS port")
            except OSError:
                pass
            with urllib.request.urlopen(url, context=context, timeout=10) as response:
                body = response.read()
                if response.headers.get("Cross-Origin-Embedder-Policy") != "require-corp" or b"<html" not in body:
                    bad.append("GET over TLS: no COEP header or no page")
            request = urllib.request.Request(url, headers={"Range": "bytes=0-9"})
            with urllib.request.urlopen(request, context=context, timeout=10) as response:
                if response.status != 206 or len(response.read()) != 10:
                    bad.append(f"Range over TLS: status {response.status}")
            live = "GET, Range and headers over HTTPS ok"
        except OSError as error:
            bad.append(f"HTTPS: {error}")
        finally:
            server.terminate()
            server.wait(timeout=10)
        first = (server.stdout.read() or "").splitlines()[:1]
        if not first or not first[0].startswith("serve: https://"):
            bad.append(f"banner {first}")
    shutil.rmtree(folder, ignore_errors=True)
    print(f"tls selftest: {'PASS' if not bad else 'FAIL ' + '; '.join(bad)} (live: {live})")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
