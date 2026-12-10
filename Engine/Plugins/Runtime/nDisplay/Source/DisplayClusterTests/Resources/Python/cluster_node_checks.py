# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""In-node checks of the nDisplay runtime script API (cluster script checks).

Runs inside every node of a local two-node cluster (Node_0 primary, Node_1 secondary) started with
-game -dc_cluster -dc_cfg=<cfg> -dc_node=<id> -ExecCmds="py <this file>". Each node writes
<Project>/Saved/nDisplayScriptChecks/ClusterNodeChecks_<NodeId>.json: check name -> true, or the failure as a string.
The primary finally drops Node_1 and quits the cluster, so run it on a scratch cluster only. With the environment
variable NDISPLAY_SCRIPT_CHECKS_MODE=failover, Node_0 quits instead, and Node_1 checks that it becomes the primary node
and keeps the replicated values (the cluster needs failover enabled).
"""
import json
import os

import unreal

LIB = unreal.DisplayClusterBlueprintLib
NODE_ID = LIB.get_node_id()
IS_PRIMARY = LIB.is_primary()
OUT_DIR = os.path.join(unreal.Paths.project_saved_dir(), "nDisplayScriptChecks")
OUT_FILE = os.path.join(OUT_DIR, f"ClusterNodeChecks_{NODE_ID}.json")
FAILOVER_MODE = os.environ.get("NDISPLAY_SCRIPT_CHECKS_MODE", "") == "failover"
TARGET_CVAR = "r.ScreenPercentage"
TARGET_VALUE = 57.0

results = {}
received_events = []
# Cluster frames run in lockstep on every node, so waiting a number of frames lines the nodes up (with a margin for
# the frame each node's script started on)
SYNC_FRAMES = 120
state = {"frame": 0, "step": "sync_start", "wait_until": SYNC_FRAMES, "handle": None}


def check(name, cond, detail=""):
    results[name] = True if cond else (str(detail) or "failed")


def expect_raise(name, fn, *args, contains=""):
    try:
        fn(*args)
    except Exception as e:  # RaiseScriptError -> RuntimeError
        check(name, contains.lower() in str(e).lower(), e)
        return
    check(name, False, "did not raise")


def write_results():
    os.makedirs(OUT_DIR, exist_ok=True)
    with open(OUT_FILE, "w") as f:
        json.dump(results, f, indent=1, sort_keys=True)


# A Python listener of cluster events (Python classes can't implement the listener interface)
receiver = unreal.DisplayClusterClusterEventReceiver()
receiver.on_cluster_event_json.add_callable(lambda event: received_events.append((event.name, dict(event.parameters))))


def step_sync_start():
    # Every node has its receiver before the primary emits anything
    if state["frame"] < state["wait_until"]:
        return "sync_start"
    return step_start()


def step_start():
    # The failover-aware primary id
    check("primary node id", LIB.get_primary_node_id() == "Node_0", LIB.get_primary_node_id())
    check("config path", LIB.get_config_path().lower().endswith(".ndisplay"), LIB.get_config_path())
    check("render sync types", "ethernet" in LIB.get_render_sync_policy_types(), LIB.get_render_sync_policy_types())
    check("input sync types", "ReplicatePrimary" in LIB.get_input_sync_policy_types(), LIB.get_input_sync_policy_types())

    if IS_PRIMARY:
        LIB.set_cluster_value("script.greeting", "hello from Node_0")
        LIB.set_cluster_value("script.persist", "kept")
        event = unreal.DisplayClusterClusterEventJson()
        event.category = "ScriptChecks"
        event.type = "ClusterNodeChecks"
        event.name = "ClusterPing"
        event.parameters = {"From": NODE_ID}
        LIB.emit_cluster_event_json(event, True)
        # A console command for Node_1 only
        LIB.execute_console_command_on_cluster(f"{TARGET_CVAR} {TARGET_VALUE:g}", ["Node_1"])
        expect_raise("execute_console_command_on_cluster raises for an inactive node",
                     LIB.execute_console_command_on_cluster, "stat unit", ["NoSuchNode"], "", contains="isn't an active cluster node")
        expect_raise("execute_console_command_on_cluster raises for an empty command",
                     LIB.execute_console_command_on_cluster, " ", [], "", contains="empty")
        expect_raise("set_cluster_value raises for an empty key", LIB.set_cluster_value, "", "x", contains="empty")
        expect_raise("drop_cluster_node raises for an inactive node", LIB.drop_cluster_node, "NoSuchNode", contains="isn't an active cluster node")
    else:
        expect_raise("set_cluster_value raises on a secondary node", LIB.set_cluster_value, "k", "v", contains="primary")
        expect_raise("remove_cluster_value raises on a secondary node", LIB.remove_cluster_value, "k", contains="primary")
        expect_raise("drop_cluster_node raises on a secondary node", LIB.drop_cluster_node, "Node_0", contains="primary")

    expect_raise("get_cluster_value raises for an unknown key", LIB.get_cluster_value, "script.missing", contains="no cluster value")
    state["wait_until"] = state["frame"] + 60
    return "observe"


def step_observe():
    if state["frame"] < state["wait_until"]:
        return "observe"

    # Values replicated from the primary
    try:
        value = LIB.get_cluster_value("script.greeting")
    except Exception as e:
        value = e
    check("cluster value replicated", value == "hello from Node_0", value)
    check("cluster value keys", "script.greeting" in LIB.get_cluster_value_keys(), LIB.get_cluster_value_keys())

    # Only Node_1 ran the command
    current = unreal.SystemLibrary.get_console_variable_float_value(TARGET_CVAR)
    if NODE_ID == "Node_1":
        check("targeted console command ran on Node_1", abs(current - TARGET_VALUE) < 0.01, current)
    else:
        check("targeted console command didn't run on Node_0", abs(current - TARGET_VALUE) >= 0.01, current)

    # The Python receiver got the event
    check("Python receiver got the JSON event", any(name == "ClusterPing" for name, _ in received_events), received_events)

    # Sync status
    status = LIB.get_sync_status()
    check("sync status has a policy", bool(status.policy_type), status)

    # This node renders its viewport
    states = LIB.get_viewport_render_states()
    check("viewport render states list this node's viewports",
          bool(states) and all(s.node_id == NODE_ID for s in states),
          [(s.viewport_id, s.node_id) for s in states])

    state["wait_until"] = state["frame"] + SYNC_FRAMES
    return "observed"


def step_observed():
    # Every node has read the values before the primary removes one
    if state["frame"] < state["wait_until"]:
        return "observed"

    if IS_PRIMARY:
        LIB.remove_cluster_value("script.greeting")
    state["wait_until"] = state["frame"] + 30
    return "removed"


def step_removed():
    if state["frame"] < state["wait_until"]:
        return "removed"
    check("removed cluster value is gone", "script.greeting" not in LIB.get_cluster_value_keys(), LIB.get_cluster_value_keys())

    # Every node writes its results before the primary drops Node_1
    write_results()
    state["wait_until"] = state["frame"] + SYNC_FRAMES
    return "written"


def step_written():
    if state["frame"] < state["wait_until"]:
        return "written"
    write_results()

    if FAILOVER_MODE:
        if IS_PRIMARY:
            # Only this node quits; Node_1 takes over as the primary node
            LIB.quit_cluster([NODE_ID])
            return "done"
        state["wait_until"] = state["frame"] + 3000
        return "failover_wait"

    if not IS_PRIMARY:
        return "done"

    # Drop Node_1 from the primary
    try:
        LIB.drop_cluster_node("Node_1")
        check("drop_cluster_node didn't raise", True)
    except Exception as e:
        check("drop_cluster_node didn't raise", False, e)
    state["wait_until"] = state["frame"] + 60
    return "dropped"


def step_dropped():
    if state["frame"] < state["wait_until"]:
        return "dropped"
    active = LIB.get_active_node_ids()
    check("Node_1 is no longer active", "Node_1" not in active, active)
    write_results()

    # Quit the (remaining) cluster, last
    LIB.quit_cluster([])
    return "done"


def step_failover_wait():
    if not LIB.is_primary() and state["frame"] < state["wait_until"]:
        return "failover_wait"
    check("Node_1 became the primary node after Node_0 quit", LIB.is_primary(), LIB.get_primary_node_id())
    state["wait_until"] = state["frame"] + 30
    return "failover_check"


def step_failover_check():
    if state["frame"] < state["wait_until"]:
        return "failover_check"
    try:
        value = LIB.get_cluster_value("script.persist")
    except Exception as e:
        value = e
    check("the new primary node keeps the replicated values", value == "kept", value)
    try:
        LIB.set_cluster_value("script.after_failover", "set")
        check("the new primary node can set values", True)
    except Exception as e:
        check("the new primary node can set values", False, e)
    write_results()
    LIB.quit_cluster([])
    return "done"


STEPS = {
    "failover_wait": step_failover_wait,
    "failover_check": step_failover_check,
    "sync_start": step_sync_start,
    "observe": step_observe,
    "observed": step_observed,
    "removed": step_removed,
    "written": step_written,
    "dropped": step_dropped,
}


def tick(delta_seconds):
    state["frame"] += 1
    step = state["step"]
    if step == "done":
        unreal.unregister_slate_post_tick_callback(state["handle"])
        return
    try:
        state["step"] = STEPS[step]()
    except Exception as e:  # record and stop instead of failing every frame
        check(f"step {step} ran", False, repr(e))
        write_results()
        state["step"] = "done"


unreal.log(f"Cluster node checks started on {NODE_ID} (primary={IS_PRIMARY})")
state["handle"] = unreal.register_slate_post_tick_callback(tick)
