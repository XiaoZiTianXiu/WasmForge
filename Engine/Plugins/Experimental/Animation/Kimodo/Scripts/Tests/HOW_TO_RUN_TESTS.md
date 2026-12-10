# Kimodo Python regression tests

`test_kimodo_nf4.py` contains 29 CPU unit and local cache integration tests using Python's standard `unittest` runner.
Use the same Python environment as the Kimodo worker. Required packages are the plugin's existing `torch`,
`transformers`, `tokenizers`, and `safetensors` dependencies. Neither bitsandbytes nor model weights are needed.
The tiny cache fixture is generated locally and removed when each test exits.

`test_kimodo_generation_progress.py` adds three tests for decoder-layer progress, batched variations, and resetting
text-encoding progress when diffusion begins. These two files contain 32 tests.

From this directory:

```powershell
python -B -m unittest discover -s .
python -B -m unittest discover -s . -v
python -B -m unittest test_kimodo_nf4.KimodoNF4Tests.test_real_cache_shards_reload_values_and_rotary_buffers -v
```

The codec checks known packed bytes, block scaling, zero blocks, invalid element counts, layer bias and dtype.
The cache checks the actual production writer and loader, weight sharding, restored rotary buffers,
exact numerical output, preserved configuration, and rejection of incompatible or incomplete caches.
All fixtures are small and offline. Standard unittest does not provide built-in coverage measurement.

`test_kimodo_model_state.py` adds twenty-two tests for the model state the worker reports to the editor: the order of the two
control block writes, control blocks of an older editor build, the detail flags for GPU, CPU fallback, parked and 4 bit
configurations read from the loaded objects, the flags for a placement or precision that cannot be read, the listener that
reports a load start, a failed load, a device move and an unload, the status codes of the access check and the request
preparation, and the record of whether the text encoder ran for the last request or the prompt came from the encoding
cache, which is cleared when a request fails early. They need no model weights.

The same file adds ten offline tests for the Hugging Face access check and the request file. They cover the check
skipped with cached weights or a loaded model, one network probe per token with a non-auth failure printed once,
authentication failures that are never cached, and request.json deleted after loading, also when parsing fails.

```powershell
$Python = 'D:/Path/To/Workspace/Sandbox/Anim/AnimSandbox/Intermediate/PipInstall/Scripts/python.exe'
& $Python -B -m unittest test_kimodo_model_state test_worker_startup_phases -v
```

## Trajectory target regressions

`test_kimodo_trajectory_targets.py` adds seven offline CPU tests for displaced target poses,
root heading, effector constraints, section endpoints, and repeated trajectory blending.
The model input integration checks use the shipped SOMA skeleton and real constraint builders,
but intercept the model call before inference. They require neither model weights nor network access.

Run only these tests with the host project's Kimodo Python environment:

```powershell
$Python = 'D:/Path/To/Workspace/Sandbox/Anim/AnimSandbox/Intermediate/PipInstall/Scripts/python.exe'
& $Python -B -m unittest test_kimodo_trajectory_targets -v
& $Python -B -m unittest test_kimodo_trajectory_targets.KimodoTrajectoryTargetTests.test_generation_blends_pose_and_effector_roots -v
```

The continuity assertions fail on the original inference path, which pins adjacent frames to the
unmodified trajectory. The frame zero check also rejects initial heading conditioning that disagrees
with the authored target.
These are local developer tests, not configured PR or nightly jobs. They do not measure model motion quality.
