# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Deterministic transport peer for editor automation. Never loads an inference model."""

import json
import os
import sys
import time


# Control block layout. Must match AnimGenOfflineWorkerProcess.cpp and the generator worker scripts.
# CTRL_STATUS_CODE carries a generator-defined phase code, 0 = no special phase.
CTRL_REQUEST_ID = 0
CTRL_STATUS = 1
CTRL_PROGRESS = 2
CTRL_CANCEL = 3
CTRL_EXIT = 4
CTRL_NUM_FRAMES_OUT = 5
CTRL_NUM_BONES_OUT = 6
CTRL_NUM_CONTACT_OUT = 7
CTRL_STATUS_CODE = 8
CTRL_GPU_MEM_USED_MIB = 9
CTRL_NUM_VARIATIONS_OUT = 10
CTRL_WORKER_STARTED = 11
CTRL_MODEL_STATE = 12
CTRL_MODEL_DETAIL_FLAGS = 13

# Status values the worker publishes into CTRL_STATUS.
STATUS_IDLE = 0
STATUS_RUNNING = 1
STATUS_DONE = 2
STATUS_ERROR = 3
STATUS_CANCELLED = 4

# Model state values the worker publishes into CTRL_MODEL_STATE, zero means it never reported. The flags
# value is arbitrary, the editor tests expect exactly this number next to the loaded state.
MODEL_STATE_NOT_LOADED = 1
MODEL_STATE_LOADED = 3
TEST_MODEL_DETAIL_FLAGS = 5

# How long the slow mode keeps a job running before it succeeds, so a test can join and leave the job meanwhile.
SLOW_MODE_SECONDS = 2.0


def main():
    with open(sys.argv[1], encoding="utf-8") as config_file:
        config = json.load(config_file)
    sys.path.insert(0, config["LearningCorePythonPath"])
    import numpy as np
    from learning_core.communicators.shared_memory import SharedMemory

    handles = []

    def map_array(name, count, dtype):
        handle = SharedMemory(config[name], create=False, size=count * np.dtype(dtype).itemsize)
        handles.append(handle)
        return np.ndarray((count,), dtype=dtype, buffer=handle.buf)

    control = map_array("ControlGuid", config["ControlNum"], np.int32)
    positions = map_array("OutPosGuid", config["MaxFrames"] * config["MaxBones"] * 3, np.float32)
    rotations = map_array("OutRotGuid", config["MaxFrames"] * config["MaxBones"] * 4, np.float32)
    contacts = map_array("OutContactGuid", config["MaxFrames"] * config["MaxContactPoints"], np.uint8)
    has_model_slots = len(control) > CTRL_MODEL_DETAIL_FLAGS
    if has_model_slots:
        control[CTRL_MODEL_STATE] = MODEL_STATE_NOT_LOADED
    previous_request = 0
    deadline = time.monotonic() + 120
    try:
        while not control[CTRL_EXIT] and time.monotonic() < deadline:
            if control[CTRL_REQUEST_ID] == previous_request:
                time.sleep(0.005)
                continue
            previous_request = int(control[CTRL_REQUEST_ID])
            deadline = time.monotonic() + 120
            with open(config["RequestJsonPath"], encoding="utf-8") as request_file:
                request = json.load(request_file)
            mode = request.get("test_mode", "success")
            control[CTRL_WORKER_STARTED] = 1
            if mode == "crash":
                os._exit(17)
            if mode == "cancel":
                while not control[CTRL_CANCEL] and not control[CTRL_EXIT] and time.monotonic() < deadline:
                    time.sleep(0.005)
                if control[CTRL_EXIT]:
                    break
                if not control[CTRL_CANCEL]:
                    print("Test worker timed out waiting for cancellation.", file=sys.stderr, flush=True)
                    return 1
                control[CTRL_STATUS] = STATUS_CANCELLED
                continue
            if mode == "slow":
                slow_deadline = time.monotonic() + SLOW_MODE_SECONDS
                while not control[CTRL_CANCEL] and not control[CTRL_EXIT] and time.monotonic() < slow_deadline:
                    time.sleep(0.005)
                if control[CTRL_EXIT]:
                    break
                if control[CTRL_CANCEL]:
                    control[CTRL_STATUS] = STATUS_CANCELLED
                    continue
            num_frames = int(request["num_frames"])
            num_variations = int(request["num_variations"])
            samples = num_frames * num_variations
            positions[:samples * 3] = 0
            positions[:samples * 3:3] = np.arange(samples, dtype=np.float32) + 1
            rotations[:samples * 4] = 0
            rotations[3:samples * 4:4] = 1
            contacts[:samples] = np.arange(samples) % 2
            metadata = {
                "result_code": 0, "frame_rate": 30, "bone_names": ["root"],
                "contact_point_names": ["root"], "contact_rear_indices": [],
                "contact_front_indices": [], "error_message": "", "num_variations": num_variations,
            }
            if mode == "error":
                metadata["result_code"] = -1
                metadata["error_message"] = "Deterministic test worker error."
            control[CTRL_NUM_FRAMES_OUT] = num_frames
            control[CTRL_NUM_BONES_OUT] = 1
            control[CTRL_NUM_CONTACT_OUT] = 1
            control[CTRL_NUM_VARIATIONS_OUT] = num_variations
            if mode == "bad_names":
                metadata["bone_names"] = ["root", "extra"]
            elif mode == "bad_frames":
                control[CTRL_NUM_FRAMES_OUT] = config["MaxFrames"] + 1
            elif mode == "stale_frames":
                control[CTRL_NUM_FRAMES_OUT] = num_frames + 1
            elif mode == "zero_frames":
                control[CTRL_NUM_FRAMES_OUT] = 0
            elif mode == "bad_variations":
                metadata["num_variations"] = num_variations + 1
            with open(config["ResultJsonPath"], "w", encoding="utf-8") as result_file:
                if mode == "bad_json":
                    result_file.write("{")
                else:
                    json.dump(metadata, result_file)
            if has_model_slots and mode != "error":
                control[CTRL_MODEL_DETAIL_FLAGS] = TEST_MODEL_DETAIL_FLAGS
                control[CTRL_MODEL_STATE] = MODEL_STATE_LOADED
            control[CTRL_STATUS] = STATUS_ERROR if mode == "error" else STATUS_DONE
        if not control[CTRL_EXIT]:
            print("Test worker inactivity deadline expired.", file=sys.stderr, flush=True)
            return 1
    finally:
        del positions, rotations, contacts, control
        for handle in handles:
            handle.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
