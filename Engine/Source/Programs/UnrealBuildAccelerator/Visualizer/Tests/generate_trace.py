# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

"""Deterministic, file-backed UBA trace for comparing both visualizers.

Uses the supported v37 wire format, with 50 sessions, late joins, early
disconnects, process statistics and long session reports. No live services.
"""
import argparse
import bisect
import math
import random
import struct
import time
from pathlib import Path


def var(value):
    value = int(value)
    result = bytearray()
    while value >= 128:
        result.append((value & 127) | 128)
        value >>= 7
    result.append(value)
    return bytes(result)


def string(value):
    data = value.encode("ascii")
    return var(len(data)) + data


def u32(value):
    return struct.pack("<I", value)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--helpers", type=int, default=50)
    parser.add_argument("--lanes", type=int, default=32)
    parser.add_argument("--tasks-per-lane", type=int, default=35)
    parser.add_argument("--io", action="store_true", help="Include read/write timing fractions for palette checks")
    parser.add_argument("--errors", type=int, default=0)
    parser.add_argument("--diagnostics", action="store_true", help="Record failed process exits and synthetic source diagnostics for --errors")
    parser.add_argument("--cache", choices=("none", "status", "write"), default="none")
    parser.add_argument("--links", action="store_true")
    parser.add_argument("--alert", choices=("none", "throttle", "kill", "recent-kill", "both"), default="none")
    args = parser.parse_args()
    rng = random.Random(1742)
    events = []
    frequency = 10_000_000
    ticks = lambda seconds: round(seconds * frequency)

    def event(kind, at, payload=b""):
        events.append((at, len(events), bytes([kind]) + var(ticks(at)) + payload))

    process_id = 1000
    for session in range(args.helpers + 1):
        joined = 0 if session == 0 else 2 + session * 0.27
        ended = 39 if session == 0 else 26 + (session % 8) * 1.5
        name = "LOCAL-COORDINATOR" if not session else f"helper-{session:02d}"
        event(0, joined, string(name) + string(f"fixture-{session:02d}") + var(session) + u32(session))
        if args.links:
            event(38, joined + 0.01, u32(session) + string("Test helper, https://example.invalid/helper"))
        sent = received = 0
        for sample in range(round((ended - joined) * 8)):
            at = joined + sample / 8
            cpu = max(0.1, min(0.99, 0.65 + 0.2 * math.sin(at * 0.7 + session) + rng.random() * 0.1))
            sent += round(850_000 * cpu)
            received += round(1_550_000 * (1 - cpu / 2))
            available = round(32 * 2**30 * (0.02 if session == 0 and args.alert != "none" else (1 - cpu / 2)))
            payload = b"".join(var(v) for v in (session, 4, sent, received, ticks(0.002), available, 32 * 2**30))
            event(1, at, payload + struct.pack("<f", cpu))
        lanes = args.lanes * 2 if session == 0 else args.lanes
        for lane in range(lanes):
            start = joined + rng.random() * 0.2
            span = ended - start - rng.random() * 3
            for task in range(args.tasks_per_lane):
                process_id += 1
                duration = span / args.tasks_per_lane * rng.uniform(0.65, 1.15)
                stop = min(ended - 0.05, start + duration)
                if stop <= start:
                    break
                desc = f"Module.{session:02d}.{lane:02d}.{task:02d}.cpp [VerifyTrustedWio]"
                event(2, start, u32(session) + u32(process_id) + string(desc) + string("Fixture / Compile / Win64"))
                # v37 ProcessStats bit 3 = CreateFile, bit 18 = WriteFiles.
                stats = var(ticks(0.012)) + var(3)
                stats += var((1 << 3) | (1 << 18)) if args.io else var(0)
                if args.io:
                    stats += var(ticks(duration * 0.08)) + var(20)
                    stats += var(ticks(duration * (0.12 + (lane % 4) * 0.15))) + var(5)
                stats += b"".join(var(v) for v in (
                    ticks(0.02), ticks(0.003),
                    ticks(stop - start), ticks((stop - start) * 0.92),
                    400_000, 328_000_000, ticks(0.008)
                ))
                stats += struct.pack("<H", 0) + var(0) + struct.pack("<H", 0)
                failure = args.diagnostics and process_id <= 1000 + args.errors
                logs = b""
                if failure:
                    message = (f"C:\\UBA Fixture\\Source\\Module{process_id - 1000}.cpp(42,7): error C2065: 'MissingValue': undeclared identifier\r\n"
                               "C:\\UBA Fixture\\Include\\Types.h:19:3: note: declaration is here")
                    logs = bytes([2]) + string(message)
                event(3, stop, u32(process_id) + u32(1 if failure else 0) + stats + logs + bytes([255]))
                start = stop + rng.random() * 0.06
        lines = [f"Session: {name}", "Synthetic compatibility/performance fixture",
                 "----- Detours stats summary -----"]
        lines += [f"Operation {n:02d}          {n * 127:8d}     {n * 13:5d}ms" for n in range(1, 120)]
        lines += ["----- Storage stats summary -----", "ReceiveCas         3872       626ms", "SendCas            7043       38.8s"]
        event(13, ended, u32(session) + u32(len(lines)) + b"".join(string(s) for s in lines))
        if session and session % 3 == 0:
            event(15, ended + 0.01, u32(session))
    stops = sorted(e[0] for e in events if e[2][0] == 3)
    for half_second in range(80):
        at = half_second / 2
        event(26, at, var(process_id - 1000) + var(bisect.bisect_right(stops, at)) + var(max(0, args.errors)))
    event(26, 39.9, var(process_id - 1000) + var(process_id - 1000) + var(max(0, args.errors)))
    # UBA can emit zero scheduler cache counters even in a non-cache build.
    event(20, 0.02, var(1) + var(6) + string("Hits 0 Misses 0") + bytes([2]) + string(""))
    if args.cache == "status":
        event(20, 2.0, var(1) + var(6) + string("Hits 12 Misses 3") + bytes([2]) + string(""))
    elif args.cache == "write":
        event(24, 2.0, var(1001))
        event(25, 2.1, var(1001) + bytes([1]) + var(4096))
    if args.alert in ("throttle", "both"):
        event(36, 0.1, bytes([1]))
        event(36, 38, bytes([0]))
    if args.alert in ("kill", "both"):
        for half_second in range(1, 60):
            event(37, half_second / 2, u32(1001))
    elif args.alert == "recent-kill":
        event(37, 0.1, u32(1001))
    # The file reader treats EOF as completion; retain connected sessions to test policy separately.
    body = b"".join(e[2] for e in sorted(events))
    header = u32(0) + u32(37) + u32(0) + var(round((time.time() - 40) * 1e6)) + var(frequency) + var(1)
    data = header + body
    data = u32(len(data)) + data[4:]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print(f"{args.helpers} helpers, {process_id - 1000} processes, {len(data)} bytes: {args.output}")


if __name__ == "__main__":
    main()
