#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Black-box Windows/Linux tests. Run with: python DirectoryPoolRegression.py <UbaCli>

Uses native Python children and socket barriers (no polling/sleeps). All storage
is confined to a temporary directory. Run against a built UbaCli with its DLLs/SOs.
"""

import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile


def worker():
    with socket.create_connection(("127.0.0.1", int(sys.argv[2]))) as connection:
        connection.sendall(b"ready")
        connection.recv(1)


class Run:
    def __init__(self, cli, pool, runs):
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen()
        self.connection = None
        self.output = tempfile.TemporaryFile()
        command = [
            str(cli), f"-dirpool={pool}", "-port=0", "native",
            sys.executable, str(Path(__file__).resolve()), "--worker",
            str(self.listener.getsockname()[1]),
        ]
        self.process = subprocess.Popen(command, stdout=self.output, stderr=subprocess.STDOUT)
        runs.append(self)

    def ready(self):
        self.connection, _ = self.listener.accept()
        assert self.connection.recv(5) == b"ready"
        self.listener.close()

    def finish(self, killed=False):
        if killed and self.process.poll() is None:
            self.process.kill()
        if self.connection:
            self.connection.close()
            self.connection = None
        result = self.process.wait()
        self.output.seek(0)
        output = self.output.read().decode(errors="replace")
        if not killed:
            assert result == 0, output
        match = re.search(r"Using directory pool slot: ([^\r\n]+)", output)
        assert match, output
        return int(Path(match[1].strip()).name)

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        if self.connection:
            self.connection.close()
        self.process.wait()
        self.listener.close()
        self.output.close()


def invoke(cli, options, cwd=None):
    # The Linux orphan reaper may inherit stdout. Reap UbaCli before reading,
    # rather than waiting for pipe EOF while the reaper waits for UbaCli.
    with tempfile.TemporaryFile() as output:
        result = subprocess.run([str(cli), *options], cwd=cwd, stdout=output, stderr=subprocess.STDOUT)
        output.seek(0)
        return result.returncode, output.read().decode(errors="replace")


def check_error(cli, options, message):
    result, output = invoke(cli, options)
    assert result != 0 and message in output, output


def test(cli):
    runs = []
    with tempfile.TemporaryDirectory(prefix="uba dirpool ") as temporary:
        root = Path(temporary)
        pool = root / "pool with spaces" / "nested"
        try:
            # Argument validation must not create or claim a directory.
            for options in [
                [f"-dir={root / 'explicit'}", f"-dirpool={pool}"],
                [f"-dirpool={pool}", f"-dir={root / 'explicit'}"],
            ]:
                check_error(cli, options, "-dir and -dirpool cannot be combined")
            check_error(cli, ["-dirpool="], "-dirpool needs a value")
            check_error(cli, ["-dirpool=" + "a" * 500], "too long")
            assert not pool.exists()
            result, output = invoke(cli, ["-dirpool=unused", "-dirpool=./relative/", "-delete"], cwd=root)
            assert result == 0, output
            assert not (root / "unused").exists()
            assert (root / "relative" / "0.lock").exists()

            # Concurrent startup races creating both the pool and its first slots.
            batch = [Run(cli, pool, runs) for _ in range(4)]
            for run in batch:
                run.ready()
            assert {p.name for p in pool.iterdir() if p.is_dir()} == {"0", "1", "2", "3"}
            markers = []
            for slot in range(4):
                marker = pool / str(slot) / "retained-data.txt"
                marker.write_text(f"slot {slot}", encoding="utf-8")
                markers.append(marker)

            # Exactly one gap: the next instance must choose it, not grow.
            freed = batch[1].finish()
            replacement = Run(cli, pool, runs)
            replacement.ready()
            assert replacement.finish() == freed
            batch[0].finish()

            # With all slots free, choose the numerically lowest.
            live_slots = {batch[2].finish(), batch[3].finish()}
            assert live_slots <= {0, 1, 2, 3}
            first = Run(cli, pool, runs)
            first.ready()
            assert first.finish() == 0
            assert all(p.read_text(encoding="utf-8") == f"slot {i}" for i, p in enumerate(markers))

            # A killed owner must leave no stale claim. Keep its child alive until
            # after the kill to also exercise non-inheritance of the claim.
            crashed = Run(cli, pool, runs)
            crashed.ready()
            crashed.process.kill()
            crashed.process.wait()
            recovered = Run(cli, pool, runs)
            recovered.ready()
            assert recovered.finish() == 0
            crashed.finish(killed=True)

            # Utility deletion must not remove the lock inode; the slot is reusable.
            # Use an empty slot to isolate pool behavior from asynchronous deletion
            # of an existing session tree.
            delete_pool = root / "delete-pool"
            result, output = invoke(cli, [f"-dirpool={delete_pool}", "-delete"])
            assert result == 0, output
            lock = delete_pool / "0.lock"
            assert lock.exists() and not (delete_pool / "0").exists()
            identity = lock.stat().st_ino
            after_delete = Run(cli, delete_pool, runs)
            after_delete.ready()
            assert after_delete.finish() == 0
            assert lock.stat().st_ino == identity

            # A filesystem error must fail rather than growing/spinning forever.
            bad_pool = root / "not-a-directory"
            bad_pool.write_text("occupied", encoding="utf-8")
            check_error(cli, [f"-dirpool={bad_pool}", "-delete"], "directory")
            bad_slot_pool = root / "bad-slot"
            bad_slot_pool.mkdir()
            (bad_slot_pool / "0").write_text("occupied", encoding="utf-8")
            check_error(cli, [f"-dirpool={bad_slot_pool}", "-delete"], "not a directory")
            (bad_slot_pool / "0").unlink()
            result, output = invoke(cli, [f"-dirpool={bad_slot_pool}", "-delete"])
            assert result == 0 and not (bad_slot_pool / "1.lock").exists(), output
            bad_lock_pool = root / "bad-lock"
            bad_lock_pool.mkdir()
            (bad_lock_pool / "0.lock").mkdir()
            check_error(cli, [f"-dirpool={bad_lock_pool}", "-delete"], "lock")
            assert not (bad_lock_pool / "1").exists()

            print("PASS: concurrent growth, first-free reuse, retained data, crash release, deletion, argument and filesystem errors")
        finally:
            for run in runs:
                run.close()


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--worker":
        worker()
    else:
        if len(sys.argv) != 2:
            raise SystemExit("Usage: DirectoryPoolRegression.py <UbaCli>")
        test(Path(sys.argv[1]).resolve())
