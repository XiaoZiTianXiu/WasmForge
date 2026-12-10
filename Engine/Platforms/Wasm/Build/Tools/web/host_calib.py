"""A short host calibration for cloud web jobs: how fast is this host at what start-up does? (the engine's run harness)

  python host_calib.py --out host_speed.json [--seconds 15]

8-CPU cloud hosts fall into speed tiers that the container cannot see (a measured run: 14 s against 26-32 s per host under
-nullrhi, same GPU, Chrome, kernel, RAM and clocks): likely the physical host's memory bandwidth or L3 contention. Two
timed loops, single-threaded like the engine's start-up path: a 256 MiB memory copy (bandwidth) and a byte-code loop
(scalar CPU). host_speed is their combined time in seconds for fixed work: lower is faster, comparable across hosts of one
pool. The loops repeat for about --seconds and keep the best round, so a noisy neighbour reads as slow only if it stays.
"""

import argparse
import json
import os
import time


def memory_round(buffer: bytearray) -> float:
    start = time.perf_counter()
    copy = bytes(buffer)  # one full read and write of 256 MiB
    elapsed = time.perf_counter() - start
    del copy
    return elapsed


def cpu_round() -> float:
    start = time.perf_counter()
    total = 0
    for i in range(3_000_000):
        total = (total * 31 + i) & 0xFFFFFFFF
    return time.perf_counter() - start


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", required=True)
    parser.add_argument("--seconds", type=float, default=15.0)
    parser.add_argument("--cpus", type=int, default=0, help="run on the first N CPUs of this process, as webrun.py --cpus")
    args = parser.parse_args()
    if args.cpus and hasattr(os, "sched_setaffinity"):
        os.sched_setaffinity(0, sorted(os.sched_getaffinity(0))[:args.cpus])
    buffer = bytearray(256 << 20)
    for i in range(0, len(buffer), 4096):  # touch every page so the copy measures bandwidth, not page faults
        buffer[i] = 1
    memory, cpu = [], []
    deadline = time.perf_counter() + args.seconds
    while time.perf_counter() < deadline or len(memory) < 3:
        memory.append(memory_round(buffer))
        cpu.append(cpu_round())
    best_mem, best_cpu = min(memory), min(cpu)
    result = {"host_speed": round(best_mem + best_cpu, 4), "memcpy_256mib_s": round(best_mem, 4),
              "memcpy_gib_s": round(0.25 / best_mem, 2), "cpu_loop_s": round(best_cpu, 4), "rounds": len(memory),
              "median_mem_s": round(sorted(memory)[len(memory) // 2], 4), "median_cpu_s": round(sorted(cpu)[len(cpu) // 2], 4),
              "cpus": args.cpus or os.cpu_count()}
    with open(args.out, "w", encoding="utf-8") as handle:
        json.dump(result, handle, indent=1)
    print("host_calib " + json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
