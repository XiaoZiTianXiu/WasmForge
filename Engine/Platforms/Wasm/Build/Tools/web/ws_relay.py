"""WebSocket-to-UDP relay for the web platform's datagram sockets (Engine/Platforms/Wasm/Source/Runtime/Sockets), and TCP on request.

A browser can't send UDP, so the web build's datagram sockets send each datagram as one binary WebSocket message to this
relay, which forwards it to the UDP address in the request path, and sends each UDP reply back as one message. Run it next
to the host (a stock Windows listen or dedicated server); the host sees an ordinary UDP client per WebSocket.

  python -I ws_relay.py [--port 8889] [--bind 127.0.0.1] [--allow 127.0.0.0/8 --allow 192.168.0.0/16 ...] [--beacon-port 14001]
                        [--tcp-port 1981 ...] [--tcp-only] [--max-connections 64] [--idle-timeout 300]
Run it on the machine with the browser (the default listens on loopback only); --bind 0.0.0.0 shares it with the network.
                        [--tls-cert cert.pem --tls-key key.pem]

Endpoints:
  ws://<relay>:<port>/udp?to=<ipv4>:<port>  one client's datagrams to and from one UDP address. Only destinations inside
      --allow are relayed (default: loopback and the private IPv4 ranges), so the relay can't reach the internet.
  ws://<relay>:<port>/beacon?port=<port>    LAN discovery (OnlineSubsystemNull's LAN beacon, UDP 14001 by default): each
      message is broadcast on the relay's LAN to that port, and every datagram arriving on that port comes back as a
      message prefixed with its source (4-byte IPv4, 2-byte port, big-endian).
  ws://<relay>:<port>/tcp?to=<ipv4>:<port>  one TCP connection per WebSocket, bytes both ways in order (Unreal Trace from a web
      build to the trace server, TraceLog's Wasm platform layer). Off unless --tcp-port lists the destination port (the trace
      server's recorder is 1981); the same --allow list applies. A side whose send buffer is full stops the relay reading the
      other side, so a stream never loses bytes.
Only pages served from the relay's own IP address or machine name (or --origin) may connect, so another web page in the
same browser can't use the relay to reach the LAN. --tcp-only turns /udp and /beacon off: with --allow <ip>/32 and one
--tcp-port, the relay reaches one TCP address and nothing else (webrun.py --insights runs it so, for the trace server).
At most --max-connections WebSockets at once (default 64; more get 503 before the upgrade), and one with no message either
way for --idle-timeout seconds (default 300; 0: none) is closed. Standard library only, like serve.py.
"""

from __future__ import annotations

import argparse
import asyncio
import base64
import hashlib
import ipaddress
import json
import socket
import ssl
import struct
import sys
import time
import urllib.parse

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
# Loopback, the private ranges and shared address space (100.64.0.0/10, carrier-grade NAT and many corporate LANs)
DEFAULT_ALLOW = ["127.0.0.0/8", "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16", "100.64.0.0/10"]
MAX_MESSAGE = 64 * 1024
# A WebSocket whose send buffer is over this drops datagrams (UDP semantics) instead of buffering without bound
MAX_BUFFERED = 1024 * 1024
FORBIDDEN = b"HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
BUSY = b"HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"
# After the upgrade: at most this many WebSockets at once, and one with no message either way for IDLE_SECONDS is closed
MAX_CONNECTIONS = 64
IDLE_SECONDS = 300.0


def log(**fields) -> None:
    print(json.dumps({"t": round(time.time(), 3), **fields}), flush=True)


class WebSocketClosed(Exception):
    pass


async def read_frame(reader: asyncio.StreamReader) -> tuple[int, bytes]:
    """One frame (the browser sends single-frame binary messages; continuation frames are joined by read_message)"""
    head = await reader.readexactly(2)
    fin_opcode, mask_len = head
    opcode = fin_opcode & 0x0F
    fin = bool(fin_opcode & 0x80)
    length = mask_len & 0x7F
    if length == 126:
        length = struct.unpack("!H", await reader.readexactly(2))[0]
    elif length == 127:
        length = struct.unpack("!Q", await reader.readexactly(8))[0]
    if length > MAX_MESSAGE:
        raise WebSocketClosed(f"frame of {length} bytes")
    mask = await reader.readexactly(4) if mask_len & 0x80 else b""
    payload = await reader.readexactly(length)
    if mask:
        payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    return (opcode | (0x80 if fin else 0)), payload


async def read_message(reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> bytes:
    data = b""
    while True:
        flags, payload = await read_frame(reader)
        opcode, fin = flags & 0x0F, bool(flags & 0x80)
        if opcode == 0x8:  # close
            raise WebSocketClosed("closed by the client")
        if opcode == 0x9:  # ping: answer pong, unless the client isn't reading (a ping flood must not grow the buffer)
            if writer.transport.get_write_buffer_size() <= MAX_BUFFERED:
                write_frame(writer, 0xA, payload)
            continue
        if opcode == 0xA:
            continue
        data += payload
        if len(data) > MAX_MESSAGE:
            raise WebSocketClosed("message too large")
        if fin:
            return data


def write_frame(writer: asyncio.StreamWriter, opcode: int, payload: bytes) -> None:
    head = bytes([0x80 | opcode])
    n = len(payload)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack("!H", n)
    else:
        head += bytes([127]) + struct.pack("!Q", n)
    writer.write(head + payload)


class UdpLeg(asyncio.DatagramProtocol):
    def __init__(self, on_datagram):
        self.on_datagram = on_datagram

    def datagram_received(self, data, addr):
        self.on_datagram(data)


class BeaconPort(asyncio.DatagramProtocol):
    """One UDP port's LAN beacon traffic: a listener bound with address reuse next to any host's own beacon socket, so it
    sees every datagram broadcast to that port (hosts' replies), fanned out to the /beacon WebSockets for it"""

    def __init__(self, port: int):
        self.port = port
        self.clients: set = set()
        self.idles: dict = {}  # each client's Idle: a reply forwarded to it is traffic too
        self.sender = None  # (transport, local port) of the socket queries are broadcast from
        self.listener = None
        self.starting = None  # the start() task; every client of this port waits on the same one

    async def start(self) -> None:
        loop = asyncio.get_running_loop()
        listen = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            listen.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            listen.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            listen.bind(("0.0.0.0", self.port))
            self.listener, _ = await loop.create_datagram_endpoint(lambda: self, sock=listen)
        except OSError:
            listen.close()
            raise
        send = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            send.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            send.bind(("0.0.0.0", 0))
            transport, _ = await loop.create_datagram_endpoint(asyncio.DatagramProtocol, sock=send)
        except OSError:
            send.close()
            self.close()
            raise
        self.sender = (transport, send.getsockname()[1])

    def datagram_received(self, data, addr):
        host, port = addr[0], addr[1]
        if self.sender and port == self.sender[1]:
            return  # our own broadcast query coming back
        try:
            header = ipaddress.IPv4Address(host).packed + struct.pack("!H", port)
        except ValueError:
            return
        log(event="beacon_reply", port=self.port, source=f"{host}:{port}", bytes=len(data), clients=len(self.clients))
        for writer in list(self.clients):
            if not writer.is_closing() and writer.transport.get_write_buffer_size() <= MAX_BUFFERED:
                write_frame(writer, 0x2, header + data)
                if writer in self.idles:
                    self.idles[writer].touch()

    def broadcast(self, data: bytes) -> None:
        self.sender[0].sendto(data, ("255.255.255.255", self.port))

    def close(self) -> None:
        if self.listener:
            self.listener.close()
            self.listener = None
        if self.sender:
            self.sender[0].close()
            self.sender = None


def is_ip_literal(host: str) -> bool:
    try:
        ipaddress.ip_address(host)
        return True
    except ValueError:
        return False


class Idle:
    """The last time a WebSocket's session moved a message either way; watch() returns once it has been still for the limit"""

    def __init__(self, limit: float):
        self.limit = limit
        self.last = time.monotonic()

    def touch(self) -> None:
        self.last = time.monotonic()

    async def watch(self) -> str:
        if not self.limit:
            await asyncio.Event().wait()   # no limit: never returns (cancelled with the session)
        while True:
            left = self.last + self.limit - time.monotonic()
            if left <= 0:
                return f"idle for {self.limit:g} s"
            await asyncio.sleep(left)


class Relay:
    def __init__(self, allow: list[str], origins: list[str], beacon_ports: list[int], tcp_ports: list[int] | None = None,
                 tcp_only: bool = False, max_connections: int = MAX_CONNECTIONS, idle_seconds: float = IDLE_SECONDS):
        self.tcp_only = tcp_only
        self.max_connections = max_connections
        self.idle_seconds = idle_seconds
        self.connections = 0
        self.beacon_ports = set(beacon_ports)
        self.tcp_ports = set(tcp_ports or [])
        self.allow = [ipaddress.ip_network(a, strict=False) for a in allow]
        self.origins = [o.rstrip("/").lower() for o in origins]
        self.next_client = 1
        self.beacons: dict[int, BeaconPort] = {}
        self.own_names = {name.lower() for name in (socket.gethostname(), socket.getfqdn()) if name}

    async def handle_beacon(self, reader, writer, port: int, peer) -> None:
        # Register the port and this client before awaiting start(), so a second connection arriving meanwhile shares this
        # listener instead of binding its own, and a client leaving meanwhile can't close it under this one
        beacon = self.beacons.get(port)
        if beacon is None:
            beacon = BeaconPort(port)
            beacon.starting = asyncio.ensure_future(beacon.start())
            self.beacons[port] = beacon
        beacon.clients.add(writer)
        queries = 0
        reason = "closed"
        try:
            try:
                await beacon.starting
            except OSError as error:
                reason = f"bind failed: {error}"
                if self.beacons.get(port) is beacon:
                    del self.beacons[port]  # so the next connection retries instead of waiting on the failed start
                return
            log(event="beacon_open", port=port, peer=str(peer), clients=len(beacon.clients))
            idle = Idle(self.idle_seconds)
            beacon.idles[writer] = idle

            async def pump() -> str:
                nonlocal queries
                while True:
                    data = await read_message(reader, writer)
                    idle.touch()
                    queries += 1
                    beacon.broadcast(data)

            reason = await first_of(pump(), idle.watch())
        except WebSocketClosed as error:
            reason = str(error)
        except (asyncio.IncompleteReadError, ConnectionError) as error:
            reason = type(error).__name__
        finally:
            beacon.clients.discard(writer)
            beacon.idles.pop(writer, None)
            if not beacon.clients:
                beacon.close()
                if self.beacons.get(port) is beacon:
                    del self.beacons[port]
            log(event="beacon_close", port=port, reason=reason, queries=queries)
            try:
                write_frame(writer, 0x8, b"")
                writer.close()
            except Exception:
                pass

    async def handle_tcp(self, reader, writer, host: str, port: int, peer) -> None:
        """One TCP connection for one WebSocket: each message's bytes go to the TCP socket in order, and what the TCP socket
        sends comes back as binary messages. Backpressure both ways: over MAX_BUFFERED waiting on one side, the relay stops
        reading the other (the browser's WebSocket and the TCP peer then slow down), so nothing is dropped."""
        client = self.next_client
        self.next_client += 1
        target = f"{host}:{port}"
        stats = {"to_tcp": 0, "to_ws": 0, "bytes_to_tcp": 0, "bytes_to_ws": 0}
        try:
            tcp_reader, tcp_writer = await asyncio.wait_for(asyncio.open_connection(host, port), 10)
        except (OSError, asyncio.TimeoutError) as error:
            log(event="tcp_connect_failed", client=client, peer=str(peer), to=target, error=str(error) or type(error).__name__)
            try:
                write_frame(writer, 0x8, struct.pack("!H", 1011))
                writer.close()
            except Exception:
                pass
            return
        log(event="tcp_open", client=client, peer=str(peer), to=target, tcp_local=str(tcp_writer.get_extra_info("sockname")))
        idle = Idle(self.idle_seconds)

        async def ws_to_tcp() -> str:
            while True:
                data = await read_message(reader, writer)
                idle.touch()
                stats["to_tcp"] += 1
                stats["bytes_to_tcp"] += len(data)
                tcp_writer.write(data)
                if tcp_writer.transport.get_write_buffer_size() > MAX_BUFFERED:
                    await tcp_writer.drain()
                    idle.touch()  # the drain finishing is the peer taking data: a slow reader is not an idle one

        async def tcp_to_ws() -> str:
            while True:
                data = await tcp_reader.read(60000)
                if not data:
                    return "closed by the TCP peer"
                idle.touch()
                stats["to_ws"] += 1
                stats["bytes_to_ws"] += len(data)
                write_frame(writer, 0x2, data)
                if writer.transport.get_write_buffer_size() > MAX_BUFFERED:
                    await writer.drain()
                    idle.touch()

        tasks = [asyncio.ensure_future(ws_to_tcp()), asyncio.ensure_future(tcp_to_ws()), asyncio.ensure_future(idle.watch())]
        reason = "closed"
        try:
            done, _ = await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
            error = next(iter(done)).exception()
            if isinstance(error, WebSocketClosed):
                reason = str(error)
            elif error is not None:
                reason = type(error).__name__
            else:
                reason = next(iter(done)).result()
        finally:
            for task in tasks:
                task.cancel()
            await asyncio.gather(*tasks, return_exceptions=True)  # reap both pumps (no unretrieved task errors)
            try:
                await asyncio.wait_for(tcp_writer.drain(), 10)  # the stream's tail reaches the server before the close
            except Exception as error:
                reason += f"; TCP flush failed: {type(error).__name__}"
            tcp_writer.close()
            try:
                await asyncio.wait_for(tcp_writer.wait_closed(), 5)
            except Exception:
                pass  # a peer that already reset the connection
            log(event="tcp_close", client=client, to=target, reason=reason, **stats)
            try:
                write_frame(writer, 0x8, b"")
                writer.close()
            except Exception:
                pass

    def origin_allowed(self, headers: dict) -> bool:
        """A browser always sends Origin. Allowed: no Origin (a non-browser client), an --origin entry, or a page served
        from the same host as the relay (the usual setup: serve.py and this relay on one machine) when that host is an IP
        address, a loopback name or this machine's own name. Any other name needs --origin: a page on an attacker's domain
        that rebinds its DNS to this machine sends a matching Origin and Host, so a matching name alone proves nothing."""
        origin = headers.get("origin", "").rstrip("/").lower()
        if not origin:
            return True
        if origin in self.origins or "*" in self.origins:
            return True
        page_host = urllib.parse.urlsplit(origin).hostname or ""
        relay_host = (urllib.parse.urlsplit("//" + headers.get("host", "")).hostname or "").lower()
        loopback = {"localhost", "127.0.0.1", "::1"}
        if page_host in loopback and relay_host in loopback:
            return True
        return page_host == relay_host and (is_ip_literal(relay_host) or relay_host in self.own_names)

    def allowed(self, host: str) -> bool:
        try:
            ip = ipaddress.ip_address(host)
        except ValueError:
            return False
        return ip.version == 4 and any(ip in net for net in self.allow)

    async def handle(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        """One connection: the request, then (upgraded) one session, counted against --max-connections while it lasts. Only
        an upgrade takes a slot: a connection that never finishes its request holds none"""
        slot = {"held": False}
        try:
            await self.handle_request(reader, writer, slot)
        finally:
            if slot["held"]:
                self.connections -= 1

    async def handle_request(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter, slot: dict) -> None:
        peer = writer.get_extra_info("peername")
        try:
            request = await asyncio.wait_for(reader.readuntil(b"\r\n\r\n"), 10)
        except (asyncio.IncompleteReadError, asyncio.LimitOverrunError, asyncio.TimeoutError):
            writer.close()
            return
        lines = request.decode("latin-1").split("\r\n")
        method, path, _ = (lines[0].split(" ") + ["", "", ""])[:3]
        headers = {}
        for line in lines[1:]:
            if ":" in line:
                k, v = line.split(":", 1)
                headers[k.strip().lower()] = v.strip()
        url = urllib.parse.urlsplit(path)
        query = urllib.parse.parse_qs(url.query)
        target = query.get("to", [""])[0]
        host, _, port_text = target.rpartition(":")
        key = headers.get("sec-websocket-key")
        is_upgrade = method == "GET" and bool(key) and headers.get("upgrade", "").lower() == "websocket"
        if is_upgrade and not self.origin_allowed(headers):
            # Without this, any web page the user opens could use the relay to send UDP into their LAN
            log(event="refused_origin", peer=str(peer), origin=headers.get("origin", ""))
            writer.write(FORBIDDEN)
            await writer.drain()
            writer.close()
            return
        if is_upgrade and self.connections >= self.max_connections:
            # every open WebSocket holds a socket (and a UDP or TCP leg) until it closes: a page cannot open them without bound
            log(event="refused_busy", peer=str(peer), connections=self.connections, max=self.max_connections)
            writer.write(BUSY)
            await writer.drain()
            writer.close()
            return
        if is_upgrade:
            self.connections += 1
            slot["held"] = True
        if is_upgrade and self.tcp_only and url.path in ("/udp", "/beacon"):
            # --tcp-only (webrun.py --insights): only the trace server's TCP address, no datagrams into the network
            log(event="refused_tcp_only", peer=str(peer), path=url.path)
            writer.write(FORBIDDEN)
            await writer.drain()
            writer.close()
            return
        if is_upgrade and url.path == "/beacon":
            beacon_port = query.get("port", [""])[0]
            if not beacon_port.isdigit() or int(beacon_port) not in self.beacon_ports:
                # Only the LAN beacon port(s): this channel broadcasts whatever it is sent onto the relay's LAN
                log(event="refused_beacon", peer=str(peer), port=beacon_port)
                writer.write(FORBIDDEN)
                await writer.drain()
                writer.close()
                return
            accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
            writer.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())
            await writer.drain()
            await self.handle_beacon(reader, writer, int(beacon_port), peer)
            return
        if is_upgrade and url.path == "/tcp":
            if (not port_text.isdigit() or int(port_text) not in self.tcp_ports or not self.allowed(host)):
                # Only the ports --tcp-port lists, inside --allow: the relay is not a general TCP proxy
                log(event="refused_tcp", peer=str(peer), to=target)
                writer.write(FORBIDDEN)
                await writer.drain()
                writer.close()
                return
            accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
            writer.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                          f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())
            await writer.drain()
            await self.handle_tcp(reader, writer, host, int(port_text), peer)
            return
        if not is_upgrade or url.path != "/udp":
            writer.write(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            await writer.drain()
            writer.close()
            return
        if not port_text.isdigit() or not self.allowed(host) or not 0 < int(port_text) < 65536:
            log(event="refused", peer=str(peer), to=target)
            writer.write(b"HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            await writer.drain()
            writer.close()
            return
        accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
        writer.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      f"Sec-WebSocket-Accept: {accept}\r\n\r\n").encode())
        await writer.drain()

        client = self.next_client
        self.next_client += 1
        stats = {"to_udp": 0, "to_ws": 0, "bytes_to_udp": 0, "bytes_to_ws": 0}

        idle = Idle(self.idle_seconds)

        def to_ws(data: bytes) -> None:
            if writer.is_closing() or writer.transport.get_write_buffer_size() > MAX_BUFFERED:
                return
            idle.touch()
            stats["to_ws"] += 1
            stats["bytes_to_ws"] += len(data)
            write_frame(writer, 0x2, data)

        loop = asyncio.get_running_loop()
        # One UDP socket per WebSocket, so the host sees each browser as its own client (its own ephemeral port)
        transport, _ = await loop.create_datagram_endpoint(lambda: UdpLeg(to_ws), remote_addr=(host, int(port_text)))
        log(event="open", client=client, peer=str(peer), to=target, udp_local=str(transport.get_extra_info("sockname")))
        reason = "closed"

        async def pump() -> str:
            while True:
                data = await read_message(reader, writer)
                idle.touch()
                stats["to_udp"] += 1
                stats["bytes_to_udp"] += len(data)
                transport.sendto(data)

        try:
            reason = await first_of(pump(), idle.watch())
        except WebSocketClosed as error:
            reason = str(error)
        except (asyncio.IncompleteReadError, ConnectionError) as error:
            reason = type(error).__name__
        finally:
            transport.close()
            log(event="close", client=client, to=target, reason=reason, **stats)
            try:
                write_frame(writer, 0x8, b"")
                writer.close()
            except Exception:
                pass


async def first_of(*jobs) -> str:
    """Runs the jobs until the first ends; cancels the others. Returns that one's result, or raises its error"""
    tasks = [asyncio.ensure_future(job) for job in jobs]
    try:
        done, _ = await asyncio.wait(tasks, return_when=asyncio.FIRST_COMPLETED)
        return next(iter(done)).result()
    finally:
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)


async def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--port", type=int, default=8889)
    parser.add_argument("--bind", default="127.0.0.1",
                        help="address to listen on. The default serves only a browser on this machine; 0.0.0.0 lets "
                             "other machines use the relay (and so send UDP into this machine's network)")
    parser.add_argument("--beacon-port", type=int, action="append",
                        help="UDP port /beacon may broadcast to (repeatable; default 14001, the LAN beacon's port)")
    parser.add_argument("--allow", action="append", help="IPv4 network a destination may be in (repeatable)")
    parser.add_argument("--tcp-port", type=int, action="append", default=[],
                        help="TCP port /tcp may connect to (repeatable; none by default, which turns /tcp off). "
                             "1981 is the trace server's recorder port, for Unreal Trace from a web build")
    parser.add_argument("--origin", action="append", default=[],
                        help="page origin allowed to use the relay, e.g. https://games.example.com (repeatable; '*' allows any). "
                             "Pages served from the relay's own IP address, loopback or machine name are always allowed; "
                             "any other host name must be listed")
    parser.add_argument("--tcp-only", action="store_true",
                        help="refuse /udp and /beacon: only /tcp to the --tcp-port ports inside --allow (webrun.py --insights)")
    parser.add_argument("--max-connections", type=int, default=MAX_CONNECTIONS,
                        help=f"WebSockets open at once (default {MAX_CONNECTIONS}; more get 503)")
    parser.add_argument("--idle-timeout", type=float, default=IDLE_SECONDS,
                        help=f"seconds a WebSocket may move no message either way before it is closed (default {IDLE_SECONDS:g}; 0: none)")
    parser.add_argument("--tls-cert", help="PEM certificate: serve wss:// (an https page can only reach wss://)")
    parser.add_argument("--tls-key", help="PEM private key for --tls-cert")
    args = parser.parse_args(argv)
    relay = Relay(args.allow or DEFAULT_ALLOW, args.origin, args.beacon_port or [14001], args.tcp_port, args.tcp_only,
                  args.max_connections, args.idle_timeout)
    context = None
    if args.tls_cert:
        context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
        context.load_cert_chain(args.tls_cert, args.tls_key)
    server = await asyncio.start_server(relay.handle, args.bind, args.port, ssl=context)
    scheme = "wss" if context else "ws"
    log(event="listening", url=f"{scheme}://{args.bind}:{args.port}/udp?to=<ip>:<port>", allow=[str(n) for n in relay.allow],
        tcp_ports=sorted(relay.tcp_ports), tcp_only=relay.tcp_only, max_connections=relay.max_connections,
        idle_timeout=relay.idle_seconds)
    async with server:
        await server.serve_forever()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(asyncio.run(main()))
    except KeyboardInterrupt:
        pass
