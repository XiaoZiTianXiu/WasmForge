# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import contextlib
import importlib.util
import io
import os
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

import torch

KIMODO_PYTHON_DIR = Path(__file__).resolve().parents[2] / "Content" / "Python" / "kimodo"
sys.path.insert(0, str(KIMODO_PYTHON_DIR))
import kimodo_generate


def load_worker_module():
    """Load kimodo_worker.py without running its main loop."""
    worker_path = KIMODO_PYTHON_DIR / "kimodo_worker.py"
    spec = importlib.util.spec_from_file_location(worker_path.stem, worker_path)
    worker = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(worker)
    return worker


class AssignmentTrackingControl:
    """Stands in for the shared control block and records every slot write in order."""

    def __init__(self, size):
        self.size = size
        self.assignments = []

    def __setitem__(self, control_index, value):
        self.assignments.append((control_index, value))


class FailingControl:
    """A control block whose writes fail, as a mapping that went away would."""

    size = 64

    def __setitem__(self, control_index, value):
        raise OSError("The shared memory is gone.")


class FakeTensor:
    """Stands in for a tensor on a device this machine may not have. Only its type is read."""

    def __init__(self, device_type):
        self.device = types.SimpleNamespace(type=device_type)


class NF4Linear:
    """Named like the quantized layer, which the precision detection knows by its type name."""


class FakeModule:
    """A module with one tensor on the given device type, or without any tensor for None."""

    def __init__(self, device_type, is_nf4=False):
        self._device_type = device_type
        self._is_nf4 = is_nf4

    def parameters(self):
        return iter([FakeTensor(self._device_type)] if self._device_type else [])

    def modules(self):
        return iter([NF4Linear()] if self._is_nf4 else [object()])


class _CachedTextEncoder:
    """Named like the caching proxy of kimodo_generate, which is recognized by its type name."""

    def __init__(self, compute_device, storage_type, is_nf4=True, park_on_cpu=False):
        self._compute_device = compute_device
        self._park_on_cpu = park_on_cpu
        self._inner = types.SimpleNamespace(model=FakeModule(storage_type, is_nf4))


def make_state(model_device_type, text_encoder):
    """A persistent state that holds a loaded model whose weights sit on the given device type."""
    denoiser = FakeModule(model_device_type)
    model = types.SimpleNamespace(text_encoder=text_encoder, denoiser=denoiser)
    return types.SimpleNamespace(
        model_cache=(model, 30, "cpu"), loaded_device="cpu",
        loaded_text_encoder_device=None, loaded_text_encoder_parked=None,
        loaded_text_encoder_precision=None)


class WorkerModelStatePublishTests(unittest.TestCase):
    # 1. Publish the loaded state with flags through a control block that has both model slots.
    # 2. Verify that the flags are written before the state, so loaded never has old flags.
    def test_loaded_state_writes_the_flags_before_the_state(self):
        worker = load_worker_module()
        control = AssignmentTrackingControl(worker.CTRL_MODEL_DETAIL_FLAGS + 1)
        worker._publish_model_state(control, worker.MODEL_STATE_LOADED, 21)
        self.assertEqual(control.assignments, [
            (worker.CTRL_MODEL_DETAIL_FLAGS, 21),
            (worker.CTRL_MODEL_STATE, worker.MODEL_STATE_LOADED),
        ])

    # 1. Publish not loaded and loading with stale flags given by the caller.
    # 2. Verify that the state is written first and the flags are cleared after it.
    def test_other_states_write_the_state_first_and_clear_the_flags(self):
        worker = load_worker_module()
        for model_state in (worker.MODEL_STATE_NOT_LOADED, worker.MODEL_STATE_LOADING):
            with self.subTest(model_state=model_state):
                control = AssignmentTrackingControl(worker.CTRL_MODEL_DETAIL_FLAGS + 1)
                worker._publish_model_state(control, model_state, 21)
                self.assertEqual(control.assignments, [
                    (worker.CTRL_MODEL_STATE, model_state),
                    (worker.CTRL_MODEL_DETAIL_FLAGS, 0),
                ])

    # 1. Publish through control blocks of an older editor build, which end before the model slots.
    # 2. Verify that nothing is written, and that the phase code publish is unchanged.
    def test_control_block_without_the_model_slots_is_left_alone(self):
        worker = load_worker_module()
        for size in (worker.CTRL_WORKER_STARTED + 1, worker.CTRL_MODEL_STATE + 1):
            with self.subTest(size=size):
                control = AssignmentTrackingControl(size)
                worker._publish_model_state(control, worker.MODEL_STATE_LOADED, 21)
                self.assertEqual(control.assignments, [])
        control = AssignmentTrackingControl(worker.CTRL_MODEL_DETAIL_FLAGS + 1)
        worker._publish_status_code(control, 7)
        self.assertEqual(control.assignments, [
            (worker.CTRL_STATUS_CODE, 7),
            (worker.CTRL_WORKER_STARTED, 1),
        ])

    # 1. Publish through a control block whose writes raise.
    # 2. Verify that the publish swallows the error, since reporting must not fail a generation.
    def test_failing_control_block_does_not_raise(self):
        worker = load_worker_module()
        worker._publish_model_state(FailingControl(), worker.MODEL_STATE_LOADED, 1)

    # 1. Compare the state values of the worker with the ones kimodo_generate reports.
    # 2. Verify that both use the transport values, and that zero stays reserved for not reported.
    def test_worker_and_generator_agree_on_the_state_values(self):
        worker = load_worker_module()
        self.assertEqual(
            (worker.MODEL_STATE_NOT_LOADED, worker.MODEL_STATE_LOADING, worker.MODEL_STATE_LOADED),
            (1, 2, 3))
        self.assertEqual(
            (kimodo_generate.MODEL_STATE_NOT_LOADED, kimodo_generate.MODEL_STATE_LOADING,
             kimodo_generate.MODEL_STATE_LOADED),
            (1, 2, 3))
        self.assertEqual((worker.CTRL_MODEL_STATE, worker.CTRL_MODEL_DETAIL_FLAGS), (12, 13))


class KimodoModelStateTests(unittest.TestCase):
    MODEL_ON_GPU = kimodo_generate.KIMODO_MODEL_DETAIL_MODEL_ON_GPU
    LOADED = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_LOADED
    ON_GPU = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_ON_GPU
    PARKED = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_PARKED
    NF4 = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_NF4
    PLACEMENT_UNKNOWN = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_PLACEMENT_UNKNOWN
    PRECISION_UNKNOWN = kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_PRECISION_UNKNOWN
    MODEL_UNKNOWN = kimodo_generate.KIMODO_MODEL_DETAIL_MODEL_DEVICE_UNKNOWN

    def read_state(self, state):
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            return kimodo_generate.get_model_state()

    def read_flags(self, state):
        model_state, detail_flags = self.read_state(state)
        self.assertEqual(model_state, kimodo_generate.MODEL_STATE_LOADED)
        return detail_flags

    # 1. Read the state without a cached model, and with the loading mark set next to a model.
    # 2. Verify not loaded and loading, both without detail flags.
    def test_no_model_and_loading_report_no_flags(self):
        empty_state = types.SimpleNamespace(model_cache=None)
        self.assertEqual(self.read_state(empty_state), (kimodo_generate.MODEL_STATE_NOT_LOADED, 0))
        loading_state = make_state("cuda", _CachedTextEncoder("cuda:0", "cpu"))
        loading_state.model_loading = True
        self.assertEqual(self.read_state(loading_state), (kimodo_generate.MODEL_STATE_LOADING, 0))

    # 1. Read the three placements of a 4 bit text encoder next to a model on the GPU.
    # 2. Verify the documented values: 19 on the CPU, 23 resident on the GPU, 31 parked.
    def test_the_three_text_encoder_placements(self):
        on_cpu = make_state("cuda", _CachedTextEncoder("cpu", "cpu"))
        resident = make_state("cuda", _CachedTextEncoder("cuda:0", "cuda"))
        parked = make_state("cuda", _CachedTextEncoder("cuda:0", "cpu"))
        self.assertEqual(self.read_flags(on_cpu), 19)
        self.assertEqual(self.read_flags(resident), 23)
        self.assertEqual(self.read_flags(parked), 31)

    # 1. Read a model on the CPU whose plain full precision text encoder sits inside the model.
    # 2. Verify that only the loaded text encoder is flagged, as after a CUDA and an NF4 fallback.
    def test_cpu_and_full_precision_fallbacks_show_in_the_flags(self):
        plain_encoder = types.SimpleNamespace(model=FakeModule("cpu"))
        self.assertEqual(self.read_flags(make_state("cpu", plain_encoder)), self.LOADED)

    # 1. Read a proxy that says it stays on the GPU while its weights really rest on the CPU.
    # 2. Verify that the tensors decide: the weights are reported in system RAM, not in VRAM.
    def test_weights_decide_where_the_text_encoder_rests(self):
        text_encoder = _CachedTextEncoder("cuda:0", "cpu", park_on_cpu=False)
        detail_flags = self.read_flags(make_state("cuda", text_encoder))
        self.assertEqual(detail_flags & (self.ON_GPU | self.PARKED), self.ON_GPU | self.PARKED)

    # 1. Read a text encoder without a readable module, and a model without any tensor.
    # 2. Verify the unknown bits, and that no device or precision bit is set in their place.
    def test_what_cannot_be_read_is_reported_as_unknown(self):
        unreadable_encoder = _CachedTextEncoder("cuda:0", "cpu")
        unreadable_encoder._inner = types.SimpleNamespace()
        self.assertEqual(
            self.read_flags(make_state("cuda", unreadable_encoder)),
            self.MODEL_ON_GPU | self.LOADED | self.PLACEMENT_UNKNOWN | self.PRECISION_UNKNOWN)
        self.assertEqual(self.read_flags(make_state(None, None)), self.MODEL_UNKNOWN)

    # 1. Give the model real CPU tensors.
    # 2. Verify that the tensors are read: no GPU flag and no unknown flag.
    def test_real_tensors_are_read(self):
        state = make_state("cuda", None)
        state.model_cache[0].denoiser = torch.nn.Linear(1, 1)
        self.assertEqual(self.read_flags(state), 0)


class KimodoModelStateListenerTests(unittest.TestCase):
    NOT_LOADED = kimodo_generate.MODEL_STATE_NOT_LOADED
    LOADING = kimodo_generate.MODEL_STATE_LOADING
    LOADED = kimodo_generate.MODEL_STATE_LOADED

    # 1. Register a listener, mark a load as started and let the load fail inside _get_model.
    # 2. Verify the reports: the state on registration, loading, then not loaded.
    def test_failed_load_reports_loading_then_not_loaded(self):
        state = types.SimpleNamespace(model_cache=None)
        reports = []

        def fail_after_marking(**kwargs):
            kimodo_generate._set_model_loading(True)
            raise RuntimeError("The load failed.")

        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_load_or_reuse_model", side_effect=fail_after_marking),
        ):
            kimodo_generate.set_model_state_listener(lambda *report: reports.append(report))
            with self.assertRaisesRegex(RuntimeError, "The load failed."):
                kimodo_generate._get_model()
        self.assertEqual(reports, [(self.NOT_LOADED, 0), (self.LOADING, 0), (self.NOT_LOADED, 0)])
        self.assertFalse(state.model_loading)

    # 1. Let a load run to its end inside _get_model, which is also how a canceled load ends.
    # 2. Verify the reports: not loaded, loading, then loaded with the flags of what was loaded.
    def test_completed_load_reports_loading_then_loaded(self):
        state = types.SimpleNamespace(model_cache=None)
        loaded_state = make_state("cuda", _CachedTextEncoder("cpu", "cpu"))
        reports = []

        def load(**kwargs):
            kimodo_generate._set_model_loading(True)
            state.model_cache = loaded_state.model_cache
            return state.model_cache

        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_load_or_reuse_model", side_effect=load),
        ):
            kimodo_generate.set_model_state_listener(lambda *report: reports.append(report))
            kimodo_generate._get_model()
        self.assertEqual(reports, [(self.NOT_LOADED, 0), (self.LOADING, 0), (self.LOADED, 19)])

    # 1. Ask for a cached model that sits on the CPU while the request wants it on the GPU.
    # 2. Verify that the move is reported at once with the device the weights are on afterwards.
    def test_device_move_of_a_cached_model_is_reported(self):
        state = make_state("cpu", None)
        state.loaded_device = "cuda"
        state.loaded_text_encoder_device = "cpu"
        state.loaded_text_encoder_parked = False
        state.loaded_text_encoder_precision = kimodo_generate.TEXT_ENCODER_PRECISION_FULL
        state.model_cache[0].skeleton = None
        reports = []

        def move(model, device):
            reports.append("moved")
            model.denoiser = FakeModule("cuda")

        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_get_device", return_value="cuda"),
            patch.object(kimodo_generate, "_get_text_encoder_device", return_value="cpu"),
            patch.object(kimodo_generate, "_normalize_cached_cuda_placement"),
            patch.object(kimodo_generate, "_move_kimodo_model_to", side_effect=move),
            patch.object(kimodo_generate, "_install_cached_text_encoder"),
            patch.object(kimodo_generate, "_ensure_native_soma30_buffers"),
        ):
            kimodo_generate.set_model_state_listener(lambda *report: reports.append(report))
            kimodo_generate._get_model(
                text_encoder_precision=kimodo_generate.TEXT_ENCODER_PRECISION_FULL)
        on_gpu = (self.LOADED, kimodo_generate.KIMODO_MODEL_DETAIL_MODEL_ON_GPU)
        self.assertEqual(reports, [(self.LOADED, 0), "moved", on_gpu, on_gpu])

    # 1. Unload a cached model completely with a listener registered.
    # 2. Verify that the listener hears not loaded and the cache is empty.
    def test_complete_unload_reports_not_loaded(self):
        state = make_state("cpu", None)
        reports = []
        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_clear_cuda_cache"),
        ):
            kimodo_generate.set_model_state_listener(lambda *report: reports.append(report))
            kimodo_generate.unload_kimodo(mode="complete")
        self.assertIsNone(state.model_cache)
        self.assertEqual(reports[-1], (self.NOT_LOADED, 0))

    # 1. Register a listener that raises and report a state change.
    # 2. Verify that the error does not reach the caller.
    def test_failing_listener_does_not_raise(self):
        state = types.SimpleNamespace(model_cache=None)

        def failing_listener(model_state, detail_flags):
            raise OSError("The listener failed.")

        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            kimodo_generate.set_model_state_listener(failing_listener)
            kimodo_generate._set_model_loading(True)
            kimodo_generate._set_model_loading(False)
        self.assertFalse(state.model_loading)


class FakeEncoding:
    """The result of a fake encode: it names the device it came from and moves to the CPU."""

    def __init__(self, device_type, num_sentences):
        self.device = types.SimpleNamespace(type=device_type)
        self._num_sentences = num_sentences

    def detach(self):
        return self

    def to(self, device):
        return torch.zeros(self._num_sentences, 2, 4)


class FakeInnerTextEncoder:
    """Stands in for the LLM2Vec encoder: one row per sentence on a device, and a call count."""

    def __init__(self, device_type):
        self.device_type = device_type
        self.num_calls = 0

    def __call__(self, sentences):
        self.num_calls += 1
        return FakeEncoding(self.device_type, len(sentences)), [2] * len(sentences)

    def to(self, device):
        return self


class KimodoTextEncodeReportTests(unittest.TestCase):
    ENCODED = kimodo_generate.KIMODO_MODEL_DETAIL_LAST_REQUEST_ENCODED_PROMPTS
    RAN = kimodo_generate.KIMODO_MODEL_DETAIL_LAST_REQUEST_RAN_TEXT_ENCODER
    ON_GPU = kimodo_generate.KIMODO_MODEL_DETAIL_LAST_REQUEST_TEXT_ENCODER_ON_GPU
    FROM_CACHE = kimodo_generate.KIMODO_MODEL_DETAIL_LAST_REQUEST_USED_ENCODING_CACHE
    DEVICE_UNKNOWN = kimodo_generate.KIMODO_MODEL_DETAIL_LAST_REQUEST_DEVICE_UNKNOWN
    REPORT_MASK = ENCODED | RAN | ON_GPU | FROM_CACHE | DEVICE_UNKNOWN

    def make_encoder_state(self, encode_device_type, compute_device="cpu"):
        inner = FakeInnerTextEncoder(encode_device_type)
        encoder = kimodo_generate._CachedTextEncoder(inner, compute_device, park_on_cpu=False)
        return inner, encoder, make_state("cuda", encoder)

    def read_report_flags(self):
        return kimodo_generate.get_model_state()[1] & self.REPORT_MASK

    # 1. Encode a new prompt whose result comes back on the GPU, then repeat it in a new request.
    # 2. Verify ran on the GPU for the new prompt, and from the cache without a run for the repeat.
    def test_new_prompt_runs_the_encoder_and_a_repeat_comes_from_the_cache(self):
        inner, encoder, state = self.make_encoder_state("cuda", "cuda:0")
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            self.assertEqual(self.read_report_flags(), 0)
            encoder(["A person walks."])
            self.assertEqual(self.read_report_flags(), self.ENCODED | self.RAN | self.ON_GPU)
            kimodo_generate.reset_text_encode_report()
            self.assertEqual(self.read_report_flags(), 0)
            encoder(["A person walks."])
            self.assertEqual(self.read_report_flags(), self.ENCODED | self.FROM_CACHE)
        self.assertEqual(inner.num_calls, 1)

    # 1. Encode on a proxy that is asked for the GPU while the result comes back on the CPU.
    # 2. Verify that the device of the result is reported, not the device the proxy was asked for.
    def test_the_result_decides_where_the_encode_ran(self):
        inner, encoder, state = self.make_encoder_state("cpu", "cuda:0")
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            encoder(["A person walks."])
            self.assertEqual(self.read_report_flags(), self.ENCODED | self.RAN)

    # 1. Encode one cached and one new prompt in one request, then a result without a device.
    # 2. Verify that the mixed request reports the run and the cache, and the other one unknown.
    def test_mixed_request_and_unknown_device(self):
        inner, encoder, state = self.make_encoder_state("cpu")
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            encoder(["A person walks."])
            kimodo_generate.reset_text_encode_report()
            encoder(["A person walks.", "A person jumps."])
            self.assertEqual(self.read_report_flags(), self.ENCODED | self.RAN | self.FROM_CACHE)
            kimodo_generate.reset_text_encode_report()
            inner.device_type = "somewhere"
            encoder(["A person sits."])
            unknown_flags = self.ENCODED | self.RAN | self.DEVICE_UNKNOWN
            self.assertEqual(self.read_report_flags(), unknown_flags)
        self.assertEqual(inner.num_calls, 3)

    # 1. Record and reset while the state cannot be read, and with a listener that raises.
    # 2. Verify that neither reaches the caller, since reporting must not fail a generation.
    def test_record_and_reset_never_raise(self):
        failing_state = patch.object(
            kimodo_generate, "_get_persistent_state", side_effect=RuntimeError("No state."))
        with failing_state:
            kimodo_generate._record_text_encode(True, False, "cuda")
            kimodo_generate.reset_text_encode_report()

        def failing_listener(model_state, detail_flags):
            raise OSError("The listener failed.")

        state = make_state("cpu", None)
        state.model_state_listener = failing_listener
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            kimodo_generate._record_text_encode(True, True, "cpu")
            self.assertEqual(state.text_encode_report, (True, True, False, False))

    # 1. Let a request fail its access check while the record of the request before is still set.
    # 2. Verify that the record is gone, and that the check was published under its own code.
    def test_request_that_fails_early_ends_the_record_of_the_request_before(self):
        state = make_state("cuda", None)
        state.text_encode_report = (True, False, True, False)
        status_codes = []
        token_error = (kimodo_generate.KIMODO_GENERATE_HF_TOKEN_MISSING, "No token.")
        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_check_huggingface_token", return_value=token_error),
            patch.object(kimodo_generate, "_trim_gpu_allocator"),
        ):
            output = kimodo_generate.infer_only({}, status_code_cb=status_codes.append)
        self.assertEqual(output["result_code"], kimodo_generate.KIMODO_GENERATE_HF_TOKEN_MISSING)
        self.assertIsNone(state.text_encode_report)
        self.assertEqual(status_codes, [
            kimodo_generate.KIMODO_STATUS_CHECKING_ACCESS, kimodo_generate.KIMODO_STATUS_NONE])
        self.assertEqual(kimodo_generate.KIMODO_STATUS_CHECKING_ACCESS, 13)
        self.assertEqual(kimodo_generate.KIMODO_STATUS_PREPARING_REQUEST, 14)

    # 1. Compare the bit values with the ones the editor decodes.
    # 2. Verify that they are the documented powers of two after the five resident model bits.
    def test_report_bits_match_the_editor(self):
        self.assertEqual(
            (self.ENCODED, self.RAN, self.ON_GPU, self.FROM_CACHE, self.DEVICE_UNKNOWN),
            (32, 64, 128, 256, 2048))
        self.assertEqual(
            (kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_PLACEMENT_UNKNOWN,
             kimodo_generate.KIMODO_MODEL_DETAIL_TEXT_ENCODER_PRECISION_UNKNOWN,
             kimodo_generate.KIMODO_MODEL_DETAIL_MODEL_DEVICE_UNKNOWN),
            (512, 1024, 4096))


class FakeHfApi:
    """Stands in for huggingface_hub.HfApi and records the token of every access probe."""

    def __init__(self, probed_tokens, probe_error):
        self._probed_tokens = probed_tokens
        self._probe_error = probe_error

    def auth_check(self, repo_id, token=None):
        self._probed_tokens.append(token)
        if self._probe_error is not None:
            raise self._probe_error


class KimodoHuggingFaceTokenProbeTests(unittest.TestCase):
    FIRST_TOKEN = "hf_first_fake_test_token"
    SECOND_TOKEN = "hf_second_fake_test_token"

    def run_probe(self, tokens, probe_error=None, weights_cached=False):
        """Run the token check once per given token against fresh probe caches.

        @param tokens The token get_token resolves for each successive check.
        @param probe_error The exception every auth_check raises, or None for a passing probe.
        @param weights_cached What _needs_weight_download reports, inverted. False means a download is due.
        @return The (code, message) results, the tokens auth_check saw, the printed text and the pass cache.
        """
        import huggingface_hub
        probed_tokens = []
        results = []
        probe_cache = set()
        reported_failures = set()
        printed = io.StringIO()
        for token in tokens:
            with (
                patch.object(kimodo_generate, "_probed_huggingface_token_digests", probe_cache),
                patch.object(kimodo_generate, "_reported_probe_failure_token_digests", reported_failures),
                patch.object(kimodo_generate, "_needs_weight_download",
                             return_value=not weights_cached),
                patch.object(huggingface_hub, "get_token", return_value=token),
                patch.object(huggingface_hub, "HfApi",
                             side_effect=lambda: FakeHfApi(probed_tokens, probe_error)),
                contextlib.redirect_stdout(printed),
            ):
                results.append(kimodo_generate._check_huggingface_token())
        return results, probed_tokens, printed.getvalue(), probe_cache

    # 1. Check the same token three times with a passing probe, then check a different token once.
    # 2. Verify that each token reaches the network probe exactly once and every check succeeds.
    # 3. Verify that the cache holds digests only and neither token appears in it.
    def test_passing_probe_runs_once_per_token(self):
        results, probed_tokens, _, probe_cache = self.run_probe(
            [self.FIRST_TOKEN, self.FIRST_TOKEN, self.FIRST_TOKEN, self.SECOND_TOKEN])
        self.assertEqual(results, [(kimodo_generate.KIMODO_GENERATE_SUCCESS, "")] * 4)
        self.assertEqual(probed_tokens, [self.FIRST_TOKEN, self.SECOND_TOKEN])
        self.assertEqual(len(probe_cache), 2)
        self.assertNotIn(self.FIRST_TOKEN, probe_cache)
        self.assertNotIn(self.SECOND_TOKEN, probe_cache)

    # 1. Check the same token three times, then a different token once, while every probe fails with a connection error.
    # 2. Verify that every check succeeds and is probed again, since a non-auth failure is not cached as a pass.
    # 3. Verify that the error prints once per token, the pass cache stays empty and no output contains a token.
    def test_offline_probe_failure_is_probed_again_and_printed_once_per_token(self):
        offline_error = ConnectionError("Simulated offline probe failure.")
        results, probed_tokens, printed, probe_cache = self.run_probe(
            [self.FIRST_TOKEN, self.FIRST_TOKEN, self.FIRST_TOKEN, self.SECOND_TOKEN], offline_error)
        self.assertEqual(results, [(kimodo_generate.KIMODO_GENERATE_SUCCESS, "")] * 4)
        self.assertEqual(probed_tokens,
                         [self.FIRST_TOKEN, self.FIRST_TOKEN, self.FIRST_TOKEN, self.SECOND_TOKEN])
        self.assertEqual(printed.count("Simulated offline probe failure."), 2)
        self.assertEqual(probe_cache, set())
        self.assertNotIn(self.FIRST_TOKEN, printed)
        self.assertNotIn(self.SECOND_TOKEN, printed)

    # 1. Check the same token twice while every probe fails with a gated repo error.
    # 2. Verify that both checks block with the no access code and the probe runs both times.
    def test_authentication_failure_is_never_cached(self):
        from huggingface_hub.errors import GatedRepoError
        import httpx
        response = httpx.Response(403, request=httpx.Request("GET", "https://example.invalid"))
        gated_error = GatedRepoError("Simulated gated repo refusal.", response=response)
        results, probed_tokens, _, probe_cache = self.run_probe(
            [self.FIRST_TOKEN, self.FIRST_TOKEN], gated_error)
        self.assertEqual([code for code, _ in results],
                         [kimodo_generate.KIMODO_GENERATE_HF_TOKEN_NO_ACCESS] * 2)
        self.assertTrue(all(message for _, message in results))
        self.assertEqual(probed_tokens, [self.FIRST_TOKEN, self.FIRST_TOKEN])
        self.assertEqual(probe_cache, set())

    # 1. Check with no resolvable token while the gated weights still need a download.
    # 2. Verify that the missing token code returns without a network probe.
    def test_missing_token_blocks_without_a_probe(self):
        results, probed_tokens, _, _ = self.run_probe([None])
        self.assertEqual(results[0][0], kimodo_generate.KIMODO_GENERATE_HF_TOKEN_MISSING)
        self.assertEqual(probed_tokens, [])

    # 1. Check with no token, then with a token whose probe would be refused, while the weights are cached.
    # 2. Verify that every check succeeds and HfApi is never asked, so no token is needed offline.
    def test_cached_weights_need_no_token_and_no_probe(self):
        from huggingface_hub.errors import GatedRepoError
        import httpx
        response = httpx.Response(403, request=httpx.Request("GET", "https://example.invalid"))
        gated_error = GatedRepoError("Simulated gated repo refusal.", response=response)
        results, probed_tokens, _, probe_cache = self.run_probe(
            [None, self.FIRST_TOKEN], gated_error, weights_cached=True)
        self.assertEqual(results, [(kimodo_generate.KIMODO_GENERATE_SUCCESS, "")] * 2)
        self.assertEqual(probed_tokens, [])
        self.assertEqual(probe_cache, set())

    # 1. Check with no token while this process holds a loaded model but the gated weights are not cached.
    # 2. Verify that the missing token code still returns, since a reload of that model would download them.
    def test_loaded_model_without_cached_weights_still_needs_a_token(self):
        state = make_state("cpu", None)
        with patch.object(kimodo_generate, "_get_persistent_state", return_value=state):
            results, probed_tokens, _, _ = self.run_probe([None])
        self.assertEqual(results[0][0], kimodo_generate.KIMODO_GENERATE_HF_TOKEN_MISSING)
        self.assertEqual(probed_tokens, [])

    # 1. Make the weight cache inspection raise on every call and ask three times if a download is due.
    # 2. Verify that the size heuristic answers each time and its fallback message prints only once.
    def test_weight_cache_inspection_failure_prints_once(self):
        printed = io.StringIO()
        with (
            patch.object(kimodo_generate, "_weight_cache_inspection_failure_reported", False),
            patch.object(kimodo_generate, "_base_weights_cached",
                         side_effect=OSError("Simulated cache inspection failure.")),
            patch.object(kimodo_generate, "_text_encoder_cache_bytes", return_value=0),
            contextlib.redirect_stdout(printed),
        ):
            answers = [kimodo_generate._needs_weight_download() for attempt_index in range(3)]
        self.assertEqual(answers, [True] * 3)
        self.assertEqual(printed.getvalue().count("Simulated cache inspection failure."), 1)


class WorkerRequestFileTests(unittest.TestCase):
    def setUp(self):
        self.worker = load_worker_module()
        self.temporary_directory = tempfile.TemporaryDirectory()
        self.request_json_path = os.path.join(self.temporary_directory.name, "request.json")

    def tearDown(self):
        self.temporary_directory.cleanup()

    def write_request_file(self, text):
        with open(self.request_json_path, "w", encoding="utf-8") as request_file:
            request_file.write(text)

    # 1. Write a request file with a fake token in a temporary directory and load it.
    # 2. Verify that the parsed request comes back and the file is gone from disk.
    def test_request_file_is_deleted_after_loading(self):
        self.write_request_file('{"hf_token": "hf_fake_test_token", "num_frames": 30}')
        request = self.worker._load_request(self.request_json_path)
        self.assertEqual(request["num_frames"], 30)
        self.assertFalse(os.path.exists(self.request_json_path))

    # 1. Write a request file that is not valid JSON and load it.
    # 2. Verify that the parse error reaches the caller and the file is still deleted.
    def test_request_file_is_deleted_when_parsing_fails(self):
        self.write_request_file('{"hf_token": "hf_fake_test_token", ')
        with self.assertRaises(ValueError):
            self.worker._load_request(self.request_json_path)
        self.assertFalse(os.path.exists(self.request_json_path))

    # 1. Load a request while the delete fails, then load a path that does not exist.
    # 2. Verify that the failed delete is ignored and only the read error of the missing file is raised.
    def test_delete_error_and_missing_file_are_handled(self):
        self.write_request_file('{"num_frames": 12}')
        with patch.object(self.worker.os, "remove", side_effect=PermissionError("Locked.")):
            request = self.worker._load_request(self.request_json_path)
        self.assertEqual(request["num_frames"], 12)
        os.remove(self.request_json_path)
        with self.assertRaises(FileNotFoundError):
            self.worker._load_request(self.request_json_path)


if __name__ == "__main__":
    unittest.main()
