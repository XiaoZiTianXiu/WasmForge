"""Self-test of ws_relay.py, standard library only, no browser: the relay runs in this process on loopback.

  python -I ws_relay_selftest.py

Checks: a /udp echo; a /tcp echo (8 MB through a TCP echo server, in order and complete, which also runs the relay's
backpressure); /tcp to a port --tcp-port does not list is refused; /tcp is refused when --tcp-port is not given; an upgrade
from another page's origin is refused; --tcp-only (webrun.py --insights) refuses /udp, /beacon and other hosts; an idle
WebSocket is closed; over --max-connections an upgrade gets 503. Exit 0 when every check passes.
"""

from __future__ import annotations

import asyncio
import base64
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))  # -I leaves the script's folder out
import ws_relay  # noqa: E402


async def ws_connect(port: int, path: str, origin: str | None = None):
    """A minimal WebSocket client: returns (reader, writer) after a 101, or the HTTP status line of a refusal"""
    reader, writer = await asyncio.open_connection("127.0.0.1", port)
    key = base64.b64encode(os.urandom(16)).decode()
    request = (f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n")
    if origin:
        request += f"Origin: {origin}\r\n"
    writer.write((request + "\r\n").encode())
    await writer.drain()
    response = (await reader.readuntil(b"\r\n\r\n")).decode("latin-1")
    status = response.split("\r\n", 1)[0]
    if " 101 " not in status:
        writer.close()
        return None, status
    return reader, writer


def ws_send(writer: asyncio.StreamWriter, payload: bytes, opcode: int = 0x2) -> None:
    """A client frame: masked, as a browser sends it"""
    mask = os.urandom(4)
    n = len(payload)
    head = bytes([0x80 | opcode])
    if n < 126:
        head += bytes([0x80 | n])
    elif n < 65536:
        head += bytes([0x80 | 126]) + struct.pack("!H", n)
    else:
        head += bytes([0x80 | 127]) + struct.pack("!Q", n)
    writer.write(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload)))


async def check_udp_echo(relay_port: int) -> None:
    loop = asyncio.get_running_loop()

    class Echo(asyncio.DatagramProtocol):
        def connection_made(self, transport):
            self.transport = transport

        def datagram_received(self, data, addr):
            self.transport.sendto(data, addr)

    transport, _ = await loop.create_datagram_endpoint(Echo, local_addr=("127.0.0.1", 0))
    udp_port = transport.get_extra_info("sockname")[1]
    try:
        reader, writer = await ws_connect(relay_port, f"/udp?to=127.0.0.1:{udp_port}")
        assert reader, f"/udp upgrade refused: {writer}"
        ws_send(writer, b"datagram")
        await writer.drain()
        _, payload = await asyncio.wait_for(ws_relay.read_frame(reader), 5)
        assert payload == b"datagram", payload
        writer.close()
    finally:
        transport.close()


async def check_tcp_echo(relay_port: int, tcp_port: int) -> None:
    reader, writer = await ws_connect(relay_port, f"/tcp?to=127.0.0.1:{tcp_port}")
    assert reader, f"/tcp upgrade refused: {writer}"
    total = 140 * 60000  # about 8 MB, whole chunks
    sent = bytearray()

    async def send_all():
        seed = 0
        while len(sent) < total:
            chunk = bytes((seed + i) & 0xFF for i in range(60000))
            seed += 7
            sent.extend(chunk)
            ws_send(writer, chunk)
            await writer.drain()

    sender = asyncio.ensure_future(send_all())
    received = bytearray()
    while len(received) < total:
        flags, payload = await asyncio.wait_for(ws_relay.read_frame(reader), 20)
        assert flags & 0x0F == 0x2, f"opcode {flags & 0x0F}"
        received.extend(payload)
    await sender
    assert len(received) == total, f"{len(received)} bytes echoed, {total} sent"
    assert bytes(received) == bytes(sent), "the echoed stream differs"
    ws_send(writer, b"", 0x8)
    await writer.drain()
    writer.close()


async def check_refused(relay_port: int, path: str, origin: str | None, what: str) -> None:
    reader, status = await ws_connect(relay_port, path, origin)
    assert reader is None and " 403 " in status, f"{what}: expected 403, got {status}"


async def check_idle_closed(relay_port: int, tcp_port: int) -> None:
    """--idle-timeout 1: a WebSocket that moves nothing is closed by the relay (a close frame, then the end of the stream),
    and not before its second of stillness"""
    reader, status = await ws_connect(relay_port, f"/tcp?to=127.0.0.1:{tcp_port}")
    assert reader is not None, f"upgrade refused: {status}"
    opened = time.monotonic()
    data = await asyncio.wait_for(reader.read(), 10)   # until the relay closes
    still = time.monotonic() - opened
    assert data[:1] == b"\x88", f"expected a close frame, got {data[:8]!r}"
    assert 0.9 <= still < 5, f"closed after {still:.2f} s of an idle limit of 1 s"


async def check_busy(relay_port: int, tcp_port: int) -> None:
    """--max-connections 2: a third WebSocket gets 503 while two are open; connections that never finish their request hold
    no slot (this relay has no idle limit, so the two open ones cannot expire during the check)"""
    half = [await asyncio.open_connection("127.0.0.1", relay_port) for _ in range(3)]
    for _reader, writer in half:
        writer.write(b"GET /tcp HTTP/1.1\r\n")   # never ends its headers
        await writer.drain()
    held = []
    for _ in range(2):
        reader, status = await ws_connect(relay_port, f"/tcp?to=127.0.0.1:{tcp_port}")
        assert reader is not None, f"upgrade refused: {status}"
        held.append(reader)
    reader, status = await ws_connect(relay_port, f"/tcp?to=127.0.0.1:{tcp_port}")
    assert reader is None and " 503 " in status, f"third connection: expected 503, got {status}"
    for _reader, writer in half:
        writer.close()


async def run() -> int:
    async def echo(reader, writer):
        try:
            while data := await reader.read(65536):
                writer.write(data)
                await writer.drain()
        finally:
            writer.close()

    echo_server = await asyncio.start_server(echo, "127.0.0.1", 0)
    tcp_port = echo_server.sockets[0].getsockname()[1]
    unlisted = tcp_port + 1 if tcp_port < 65535 else tcp_port - 1

    with_tcp = ws_relay.Relay(ws_relay.DEFAULT_ALLOW, [], [14001], [tcp_port])
    without_tcp = ws_relay.Relay(ws_relay.DEFAULT_ALLOW, [], [14001])
    server_a = await asyncio.start_server(with_tcp.handle, "127.0.0.1", 0)
    server_b = await asyncio.start_server(without_tcp.handle, "127.0.0.1", 0)
    port_a = server_a.sockets[0].getsockname()[1]
    port_b = server_b.sockets[0].getsockname()[1]
    # webrun.py --insights' relay (insights_relay_cmd): --tcp-only --allow 127.0.0.1/32 --tcp-port <trace port>
    tcp_only = ws_relay.Relay(["127.0.0.1/32"], [], [14001], [tcp_port], tcp_only=True, max_connections=2, idle_seconds=1)
    server_c = await asyncio.start_server(tcp_only.handle, "127.0.0.1", 0)
    port_c = server_c.sockets[0].getsockname()[1]
    capped = ws_relay.Relay(["127.0.0.1/32"], [], [14001], [tcp_port], tcp_only=True, max_connections=2, idle_seconds=0)
    server_d = await asyncio.start_server(capped.handle, "127.0.0.1", 0)
    port_d = server_d.sockets[0].getsockname()[1]

    checks = [
        ("udp echo", check_udp_echo(port_a)),
        ("tcp echo 8 MB", check_tcp_echo(port_a, tcp_port)),
        ("tcp refused port", check_refused(port_a, f"/tcp?to=127.0.0.1:{unlisted}", None, "unlisted port")),
        ("tcp off by default", check_refused(port_b, f"/tcp?to=127.0.0.1:{tcp_port}", None, "no --tcp-port")),
        ("tcp refused origin", check_refused(port_a, f"/tcp?to=127.0.0.1:{tcp_port}", "http://other.example", "origin")),
        ("tcp refused destination", check_refused(port_a, f"/tcp?to=8.8.8.8:{tcp_port}", None, "outside --allow")),
        ("tcp-only refuses udp loopback", check_refused(port_c, "/udp?to=127.0.0.1:9", None, "--tcp-only /udp")),
        ("tcp-only refuses udp private", check_refused(port_c, "/udp?to=10.0.0.1:53", None, "--tcp-only /udp")),
        ("tcp-only refuses beacon", check_refused(port_c, "/beacon?port=14001", None, "--tcp-only /beacon")),
        ("tcp-only refuses another host", check_refused(port_c, f"/tcp?to=10.0.0.1:{tcp_port}", None, "--allow 127.0.0.1/32")),
        ("tcp-only echo", check_tcp_echo(port_c, tcp_port)),
        ("idle timeout closes", check_idle_closed(port_c, tcp_port)),
        ("max connections 503", check_busy(port_d, tcp_port)),
    ]
    failed = 0
    for name, check in checks:
        try:
            await asyncio.wait_for(check, 60)
            print(f"PASS {name}", flush=True)
        except Exception as error:
            failed += 1
            print(f"FAIL {name}: {type(error).__name__}: {error}", flush=True)
    for server in (server_a, server_b, server_c, server_d, echo_server):
        server.close()
    print("ws_relay selftest: " + ("ok" if not failed else f"{failed} failed"), flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(asyncio.run(run()))
