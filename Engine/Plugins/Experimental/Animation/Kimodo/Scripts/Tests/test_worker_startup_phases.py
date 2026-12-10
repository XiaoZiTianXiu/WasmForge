# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import importlib.util
import unittest
from pathlib import Path

GENERATOR_WORKER_PATHS = [
    Path(__file__).resolve().parents[2]
    / "Content/Python/kimodo/kimodo_worker.py"
]
PUBLISHED_PHASE_CODE = 7


class WorkerStartupPhaseTests(unittest.TestCase):
    def publish_phase_code(self, worker_path, slots_past_worker_started):
        """Return worker phase assignments for a control block of the given size."""
        spec = importlib.util.spec_from_file_location(worker_path.stem, worker_path)
        worker = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(worker)
        assignments = []

        class AssignmentTrackingControl:
            size = worker.CTRL_WORKER_STARTED + slots_past_worker_started

            def __setitem__(self, control_index, value):
                assignments.append((control_index, value))

        worker._publish_status_code(AssignmentTrackingControl(), PUBLISHED_PHASE_CODE)
        return worker, assignments

    # 1. Publish a phase code through a control block that contains the worker-started slot.
    # 2. Verify that the phase code is written before the worker-started flag.
    def test_phase_code_is_published_before_the_worker_started_flag(self):
        for worker_path in GENERATOR_WORKER_PATHS:
            with self.subTest(worker=worker_path.stem):
                worker, assignments = self.publish_phase_code(worker_path, 1)
                self.assertEqual(assignments, [
                    (worker.CTRL_STATUS_CODE, PUBLISHED_PHASE_CODE),
                    (worker.CTRL_WORKER_STARTED, 1),
                ])

    # 1. Publish a phase code through a control block that stops short of the worker-started slot.
    # 2. Verify that only the in-range status slot is written.
    def test_control_block_without_worker_started_slot_publishes_only_the_phase_code(self):
        for worker_path in GENERATOR_WORKER_PATHS:
            with self.subTest(worker=worker_path.stem):
                worker, assignments = self.publish_phase_code(worker_path, 0)
                self.assertEqual(assignments, [(worker.CTRL_STATUS_CODE, PUBLISHED_PHASE_CODE)])


if __name__ == "__main__":
    unittest.main()
