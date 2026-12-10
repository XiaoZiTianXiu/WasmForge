# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import importlib
import json
import sys
import tempfile
import types
import unittest
import weakref
from pathlib import Path
from unittest.mock import patch

import torch
from torch import nn
from tokenizers import Tokenizer
from tokenizers.models import WordLevel
from transformers import BertConfig, PreTrainedTokenizerFast

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Content" / "Python" / "kimodo"))
import kimodo_nf4


class TinyRotary(nn.Module):
    def __init__(self, config, device=None):
        super().__init__()
        self.register_buffer("inv_freq", torch.arange(config.hidden_size, device=device).float(), persistent=False)


class TinyEncoder(nn.Module):
    def __init__(self, config):
        super().__init__()
        self.config = config
        self.projection = nn.Linear(16, 8)
        self.embedding = nn.Embedding(8, 16)
        self.rotary = TinyRotary(config)

    def forward(self, values):
        return self.projection(values)


class TinyWrapper:
    def __init__(self, model, tokenizer=None, pooling_mode="mean", max_length=16,
                 doc_max_length=16, skip_instruction=False):
        self.model = model
        self.tokenizer = tokenizer
        self.pooling_mode = pooling_mode
        self.max_length = max_length
        self.doc_max_length = doc_max_length
        self.skip_instruction = skip_instruction

    @staticmethod
    def _get_model_class(config_name, enable_bidirectional=True):
        return TinyEncoder


class TinyResidentEncoder:
    def __init__(self):
        self.model = nn.Sequential(nn.Linear(16, 8))
        kimodo_nf4.quantize_model_nf4(self.model, torch.float32)
        self.moves = []

    def to(self, device):
        self.moves.append(device)
        return self

    def __call__(self, descriptions):
        return torch.ones(len(descriptions), 1, 4096), [1] * len(descriptions)


class KimodoNF4Tests(unittest.TestCase):
    # Quantizes two blocks containing all NF4 codebook values in order. Checks the exact packed nibble order
    # 0x01 through 0xEF and unit block scales, then requires dequantization to reproduce every original value exactly.
    def test_codebook_has_known_packed_order_and_exact_reconstruction(self):
        weights = kimodo_nf4.NF4_CODEBOOK.repeat(8).reshape(8, 16)
        packed, scales = kimodo_nf4.quantize_nf4(weights)
        expected = torch.tensor([0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF], dtype=torch.uint8).repeat(8)
        torch.testing.assert_close(packed, expected, rtol=0, atol=0)
        torch.testing.assert_close(scales, torch.ones(2), rtol=0, atol=0)
        restored = kimodo_nf4.dequantize_nf4(packed, scales, weights.shape, torch.float32)
        torch.testing.assert_close(restored, weights, rtol=0, atol=0)

    # Quantizes one codebook block scaled by two beside an all zero block. Requires independent scales of two
    # and zero, zero block bytes encoded as 0x77, and exact reconstruction of both blocks without cross contamination.
    def test_zero_blocks_and_independent_scales(self):
        weights = torch.cat((kimodo_nf4.NF4_CODEBOOK.repeat(4) * 2, torch.zeros(64))).reshape(8, 16)
        packed, scales = kimodo_nf4.quantize_nf4(weights)
        torch.testing.assert_close(scales, torch.tensor([2.0, 0.0]), rtol=0, atol=0)
        torch.testing.assert_close(packed[32:], torch.full((32,), 0x77, dtype=torch.uint8), rtol=0, atol=0)
        restored = kimodo_nf4.dequantize_nf4(packed, scales, weights.shape, torch.float32)
        torch.testing.assert_close(restored, weights, rtol=0, atol=0)

    # Attempts to quantize tensors with 1, 63, 64, 127, and 129 elements and requires ValueError for each.
    # These sizes violate the 128 element packing alignment, including a single complete 64 element NF4 block.
    def test_partial_blocks_are_rejected(self):
        for count in (1, 63, 64, 127, 129):
            with self.subTest(count=count), self.assertRaises(ValueError):
                kimodo_nf4.quantize_nf4(torch.zeros(1, count))

    # Converts a dense linear layer with exactly representable codebook weights and nonzero bias to NF4Linear.
    # For float32, float16, and bfloat16 inputs, requires the output to retain the input dtype and exactly match
    # the dense float32 calculation cast to that dtype, including the bias contribution.
    def test_linear_preserves_bias_and_input_dtype(self):
        dense = nn.Linear(16, 8)
        with torch.no_grad():
            dense.weight.copy_(kimodo_nf4.NF4_CODEBOOK.repeat(8).reshape(8, 16))
            dense.bias.copy_(torch.arange(8) / 8)
        quantized = kimodo_nf4.NF4Linear.from_linear(dense, torch.float32)
        values = torch.arange(32, dtype=torch.float32).reshape(2, 16) / 32
        for dtype in (torch.float32, torch.float16, torch.bfloat16):
            with self.subTest(dtype=dtype):
                inputs = values.to(dtype)
                actual = quantized(inputs)
                expected = dense(inputs.float()).to(dtype)
                self.assertEqual(actual.dtype, dtype)
                torch.testing.assert_close(actual, expected, rtol=0, atol=0)

    def make_cache(self, directory):
        torch.manual_seed(12345)
        config = BertConfig(hidden_size=16, num_attention_heads=2, num_hidden_layers=1, intermediate_size=32)
        config._name_or_path = "tiny-kimodo-fixture"
        wrapper = TinyWrapper(TinyEncoder(config))
        names = kimodo_nf4.quantize_model_nf4(wrapper.model, torch.float32)
        progress = []
        with patch.object(kimodo_nf4, "NF4_WEIGHTS_SHARD_TARGET_BYTES", 32):
            kimodo_nf4.save_nf4_llm2vec(wrapper, directory, names, torch.float32, progress.append)
        tokenizer = PreTrainedTokenizerFast(
            tokenizer_object=Tokenizer(WordLevel({"[UNK]": 0, "[EOS]": 1, "walk": 2}, unk_token="[UNK]")),
            unk_token="[UNK]", eos_token="[EOS]")
        tokenizer.save_pretrained(directory)
        config_path = Path(directory) / "config.json"
        saved_config = json.loads(config_path.read_text())
        saved_config["_name_or_path"] = config._name_or_path
        config_path.write_text(json.dumps(saved_config))
        self.assertEqual(progress[-1], 1.0)
        self.assertEqual(progress, sorted(progress))
        return wrapper

    # Saves a tiny quantized encoder and tokenizer to real cache files with forced small shards, then reloads them.
    # Requires identical model output and rotary frequencies, the original model name, left tokenizer padding,
    # and no remaining meta buffers. Save and load progress must be monotonic and end at full completion.
    def test_real_cache_shards_reload_values_and_rotary_buffers(self):
        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as directory:
            original = self.make_cache(directory)
            progress = []
            reloaded = kimodo_nf4.load_nf4_llm2vec(TinyWrapper, directory, progress.append)
            values = torch.arange(32, dtype=torch.float32).reshape(2, 16) / 32
            torch.testing.assert_close(reloaded.model(values), original.model(values), rtol=0, atol=0)
            torch.testing.assert_close(reloaded.model.rotary.inv_freq, original.model.rotary.inv_freq, rtol=0, atol=0)
            self.assertEqual(reloaded.model.config._name_or_path, "tiny-kimodo-fixture")
            self.assertEqual(reloaded.tokenizer.padding_side, "left")
            self.assertEqual(progress[-1], 1.0)
            self.assertEqual(progress, sorted(progress))
            self.assertFalse(any(value.is_meta for value in reloaded.model.buffers()))

    def test_cache_reuses_packed_weights_with_another_compute_dtype(self):
        with tempfile.TemporaryDirectory(
                prefix="kimodo_nf4_test_") as directory:
            original = self.make_cache(directory)
            with patch.object(
                    kimodo_nf4, "quantize_model_nf4",
                    side_effect=AssertionError("Unexpected quantization")):
                reloaded = kimodo_nf4.load_nf4_llm2vec(
                    TinyWrapper, directory, compute_dtype=torch.bfloat16,
                    storage_dtype=torch.bfloat16)
            projection = reloaded.model.projection
            self.assertEqual(projection.compute_dtype, torch.bfloat16)
            self.assertEqual(projection.bias.dtype, torch.float32)
            original_bias = original.model.projection.bias.clone()
            torch.testing.assert_close(projection.bias, original_bias,
                                       rtol=0, atol=0)
            self.assertEqual(reloaded.model.embedding.weight.dtype,
                             torch.bfloat16)
            torch.testing.assert_close(
                reloaded.model.embedding.weight,
                original.model.embedding.weight.to(torch.bfloat16),
                rtol=0, atol=0)
            torch.testing.assert_close(
                projection.packed_weight,
                original.model.projection.packed_weight, rtol=0, atol=0)
            torch.testing.assert_close(
                projection.absmax, original.model.projection.absmax,
                rtol=0, atol=0)
            values = torch.arange(32).reshape(2, 16).to(torch.bfloat16) / 32
            weight = kimodo_nf4.dequantize_nf4(
                projection.packed_weight, projection.absmax,
                (8, 16), torch.bfloat16)
            torch.testing.assert_close(
                projection(values),
                torch.nn.functional.linear(
                    values, weight, projection.bias.to(torch.bfloat16)),
                rtol=0, atol=0)
            packed_pointer = projection.packed_weight.data_ptr()
            scales_pointer = projection.absmax.data_ptr()
            kimodo_nf4.set_nf4_compute_dtype(reloaded.model, torch.float32)
            self.assertEqual(projection.compute_dtype, torch.float32)
            self.assertEqual(
                projection.packed_weight.data_ptr(), packed_pointer)
            self.assertEqual(projection.absmax.data_ptr(), scales_pointer)
            torch.testing.assert_close(projection.bias, original_bias,
                                       rtol=0, atol=0)
            torch.testing.assert_close(
                projection(values.float()), original.model.projection(values.float()),
                rtol=0, atol=0)

    # Each metadata error must raise ValueError. Restores the metadata and deletes a referenced weight shard,
    # which must make loading fail with OSError or ValueError rather than accepting an incomplete cache.
    def test_incompatible_or_incomplete_cache_fails(self):
        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as directory:
            self.make_cache(directory)
            metadata_path = Path(directory) / kimodo_nf4.NF4_METADATA_FILE
            original = json.loads(metadata_path.read_text())
            for field, value in (("format_version", -1), ("block_size", 8), ("weight_shards", [])):
                with self.subTest(field=field):
                    metadata = dict(original)
                    metadata[field] = value
                    metadata_path.write_text(json.dumps(metadata))
                    with self.assertRaises(ValueError):
                        kimodo_nf4.load_nf4_llm2vec(TinyWrapper, directory)
            metadata_path.write_text(json.dumps(original))
            (Path(directory) / original["weight_shards"][0]).unlink()
            with self.assertRaises((OSError, ValueError)):
                kimodo_nf4.load_nf4_llm2vec(TinyWrapper, directory)


class KimodoGenerationCacheTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        global kimodo_generate
        kimodo_generate = importlib.import_module("kimodo_generate")

    def setUp(self):
        environment = patch.dict(kimodo_generate.os.environ, {"TEXT_ENCODERS_DIR": ""})
        environment.start()
        self.addCleanup(environment.stop)

    def test_cache_resolver_accepts_only_compatible_alternate_dtype(self):
        for requested_dtype, cached_dtype in (
                ("bfloat16", "float32"), ("float32", "bfloat16")):
            with (
                self.subTest(requested_dtype=requested_dtype),
                tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root,
            ):
                requested_key = {
                    "format_version":
                        kimodo_generate._TEXT_ENCODER_CACHE_VERSION,
                    "precision": "nf4", "compute_dtype": requested_dtype,
                    "weights_sha": "current_weights",
                }
                cached_key = dict(requested_key, compute_dtype=cached_dtype)
                cached_dir = (
                    Path(root) / kimodo_generate._cache_key_digest(cached_key))
                cached_dir.mkdir()
                (cached_dir / "weights.bin").write_bytes(b"nf4")
                manifest = {"key": cached_key, "files": {"weights.bin": 3}}
                manifest_path = (
                    cached_dir / kimodo_generate._TEXT_ENCODER_CACHE_MANIFEST)
                manifest_path.write_text(json.dumps(manifest))
                with (
                    patch.object(kimodo_generate, "_text_encoder_cache_root",
                                 return_value=root),
                    patch.object(kimodo_generate, "_build_complete_cache_key",
                                 return_value=requested_key),
                ):
                    cache_dir, cache_key = (
                        kimodo_generate._resolve_text_encoder_cache(
                            "nf4", "cpu"))
                    self.assertEqual(Path(cache_dir), cached_dir)
                    self.assertEqual(cache_key, cached_key)
                    manifest["key"]["weights_sha"] = "other_weights"
                    manifest_path.write_text(json.dumps(manifest))
                    cache_dir, cache_key = (
                        kimodo_generate._resolve_text_encoder_cache(
                            "nf4", "cpu"))
                    self.assertNotEqual(Path(cache_dir), cached_dir)
                    self.assertEqual(cache_key, requested_key)

    def test_nf4_placement_reuses_model_and_separates_prompt_caches(self):
        inner = TinyResidentEncoder()
        encoder = kimodo_generate._CachedTextEncoder(
            inner, "cpu", park_on_cpu=False)
        model = types.SimpleNamespace(text_encoder=encoder, skeleton=object())
        state = types.SimpleNamespace(
            model_cache=(model, 30, "cuda:0"), loaded_device="cuda:0",
            loaded_text_encoder_device="cpu", loaded_text_encoder_parked=False,
            loaded_text_encoder_precision="nf4")
        packed_pointer = inner.model[0].packed_weight.data_ptr()
        encoder._embedding_cache["cpu_only"] = object()
        with (
            patch.object(kimodo_generate, "_get_persistent_state",
                         return_value=state),
            patch.object(kimodo_generate, "_get_device",
                         return_value="cuda:0"),
            patch.object(kimodo_generate, "_normalize_cached_cuda_placement"),
            patch.object(kimodo_generate, "_get_text_encoder_device",
                         return_value="cuda:0") as device,
            patch.object(kimodo_generate, "_resolve_text_encoding_cache_file",
                         return_value=None),
            patch.object(kimodo_generate, "_ensure_native_soma30_buffers"),
            patch.object(kimodo_generate, "_trim_gpu_allocator"),
            patch.object(
                kimodo_generate, "_load_model_with_progress",
                side_effect=AssertionError("Unexpected model reload")),
        ):
            result = kimodo_generate._get_model(text_encoder_precision="nf4")
            self.assertIs(result[0], model)
            self.assertEqual(inner.moves, ["cuda:0"])
            self.assertEqual(inner.model[0].compute_dtype, torch.bfloat16)
            self.assertEqual(encoder._embedding_cache, {})
            encoder._embedding_cache["gpu_only"] = object()
            kimodo_generate._get_model(
                text_encoder_precision="nf4", park_text_encoder=True)
            self.assertTrue(encoder._park_on_cpu)
            self.assertIn("gpu_only", encoder._embedding_cache)
            device.return_value = "cpu"
            kimodo_generate._get_model(text_encoder_precision="nf4")
            self.assertEqual(inner.moves, ["cuda:0", "cpu", "cpu"])
            self.assertEqual(inner.model[0].compute_dtype, torch.float32)
            self.assertIn("cpu_only", encoder._embedding_cache)
            self.assertNotIn("gpu_only", encoder._embedding_cache)
            self.assertEqual(len(encoder._arithmetic_cache_states), 1)
            self.assertEqual(
                inner.model[0].packed_weight.data_ptr(), packed_pointer)
            self.assertEqual(state.loaded_text_encoder_device, "cpu")

            device.return_value = "cuda:0"
            with (
                patch.object(inner, "to",
                             side_effect=RuntimeError("Device move failed")),
                patch.object(kimodo_generate, "_clear_cuda_cache"),
                self.assertRaisesRegex(AssertionError,
                                       "Unexpected model reload"),
            ):
                kimodo_generate._get_model(text_encoder_precision="nf4")
            self.assertIsNone(state.model_cache)

    def test_text_only_placement_switch_reuses_nf4_encoder(self):
        inner = TinyResidentEncoder()
        encoder = kimodo_generate._CachedTextEncoder(
            inner, "cpu", park_on_cpu=False)
        with (
            patch.object(kimodo_generate, "_TEXT_ONLY_ENCODER", encoder),
            patch.object(kimodo_generate, "_TEXT_ONLY_CONFIGURATION",
                         ("nf4", "cpu", False, None)),
            patch.object(kimodo_generate, "_text_encoder_cache_root",
                         return_value=None),
            patch.object(kimodo_generate, "_resolve_text_encoding_cache_file",
                         return_value=None),
            patch.object(kimodo_generate, "_is_cuda_usable",
                         return_value=True),
            patch.object(
                kimodo_generate, "_patch_llm2vec_loading",
                side_effect=AssertionError("Unexpected encoder reload")),
        ):
            embeddings = kimodo_generate.encode_text_only(
                ["walk"], precision="nf4", compute_device="cuda:0",
                park_on_cpu=False)
            self.assertIs(kimodo_generate._TEXT_ONLY_ENCODER, encoder)
            self.assertEqual(inner.moves, ["cuda:0"])
            self.assertEqual(len(embeddings[0]), 4096)

    def test_text_only_failed_move_discards_encoder_before_reloading(self):
        class FailingEncoder(TinyResidentEncoder):
            def to(self, device):
                raise RuntimeError("Transfer failed")

        references = []

        def check_released(device):
            for reference in references:
                self.assertIsNone(reference())

        with (
            patch.object(kimodo_generate, "_TEXT_ONLY_ENCODER", None),
            patch.object(kimodo_generate, "_TEXT_ONLY_CONFIGURATION",
                         ("nf4", "cpu", False, None)),
            patch.object(kimodo_generate, "_text_encoder_cache_root",
                         return_value=None),
            patch.object(kimodo_generate, "_is_cuda_usable", return_value=True),
            patch.object(kimodo_generate, "_trim_gpu_allocator",
                         side_effect=check_released) as trim,
            patch.object(kimodo_generate, "_patch_llm2vec_loading",
                         side_effect=AssertionError("Reload reached")),
        ):
            kimodo_generate._TEXT_ONLY_ENCODER = kimodo_generate._CachedTextEncoder(
                FailingEncoder(), "cpu", park_on_cpu=False)
            references.extend((weakref.ref(kimodo_generate._TEXT_ONLY_ENCODER),
                               weakref.ref(kimodo_generate._TEXT_ONLY_ENCODER._inner)))
            with self.assertRaisesRegex(AssertionError, "Reload reached"):
                kimodo_generate.encode_text_only(
                    ["walk"], precision="nf4", compute_device="cuda:0",
                    park_on_cpu=False)
            self.assertIsNone(kimodo_generate._TEXT_ONLY_ENCODER)
            self.assertIsNone(kimodo_generate._TEXT_ONLY_CONFIGURATION)
            self.assertEqual([call.args[0] for call in trim.call_args_list],
                             ["cpu", "cuda:0"])

    def test_cpu_nf4_failure_retries_float32_storage(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        encoder = types.SimpleNamespace()
        loads = []
        failed_encoders = []

        def load_original(**kwargs):
            loads.append(kwargs)
            if len(loads) == 1:
                failed_encoder = TinyResidentEncoder()
                failed_encoders.append(weakref.ref(failed_encoder))
                return failed_encoder
            self.assertIsNone(failed_encoders[0]())
            return encoder

        def fail_quantization(failed_encoder, pending):
            raise RuntimeError("Quantization failed")

        loader = type("TestLoader", (), {
            "from_pretrained": staticmethod(load_original)})
        state = types.SimpleNamespace(text_encoder_quantization_unavailable=False)
        with (
            patch.object(llm2vec_module, "LLM2Vec", loader),
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_quantize_encoder_with_kimodo_nf4",
                         new=fail_quantization),
        ):
            kimodo_generate._patch_llm2vec_loading("nf4", "cpu")
            self.assertIs(loader.from_pretrained(torch_dtype=torch.bfloat16),
                          encoder)
        self.assertEqual(len(loads), 2)
        self.assertEqual(loads[0]["torch_dtype"], torch.bfloat16)
        self.assertEqual(loads[1]["torch_dtype"], torch.float32)
        self.assertNotIn("device_map", loads[1])
        self.assertTrue(state.text_encoder_quantization_unavailable)

    def test_legacy_nf4_module_refresh_drops_old_layer_instances(self):
        inner = TinyResidentEncoder()
        encoder = kimodo_generate._CachedTextEncoder(inner, "cpu")
        current_module = kimodo_nf4
        legacy_module = types.SimpleNamespace(NF4Linear=kimodo_nf4.NF4Linear)
        new_layer_type = type("NF4Linear", (nn.Module,), {})
        refreshed_module = types.SimpleNamespace(
            NF4Linear=new_layer_type,
            set_nf4_compute_dtype=kimodo_nf4.set_nf4_compute_dtype)
        with (
            patch.object(kimodo_generate, "kimodo_nf4", legacy_module),
            patch.object(kimodo_generate.importlib, "reload",
                         return_value=refreshed_module) as reload_module,
        ):
            self.assertFalse(kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:0", False))
            reload_module.assert_called_once_with(legacy_module)
            self.assertEqual(inner.moves, [])
        self.assertIs(kimodo_generate.kimodo_nf4, current_module)

    def test_legacy_loader_hook_is_upgraded_before_alternate_cache_load(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        pending = {"precision": "nf4", "from_cache": True}
        original_calls = []
        encoder = types.SimpleNamespace()

        def legacy_loader(**kwargs):
            self.assertEqual(pending["precision"], "full")
            self.assertFalse(pending["from_cache"])
            original_calls.append(kwargs)
            return encoder

        legacy_loader._kimodo_quantization = pending
        loader = type("TestLoader", (), {
            "from_pretrained": staticmethod(legacy_loader)})
        with (
            patch.object(llm2vec_module, "LLM2Vec", loader),
            patch.object(kimodo_nf4, "load_nf4_llm2vec",
                         return_value=encoder) as load_cache,
        ):
            kimodo_generate._patch_llm2vec_loading(
                "nf4", "cpu", "alternate_cache", {}, True)
            current_loader = loader.from_pretrained
            self.assertIs(current_loader(
                base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1]), encoder)
            self.assertEqual(load_cache.call_args.kwargs["compute_dtype"],
                             torch.float32)
            self.assertEqual(load_cache.call_args.kwargs["storage_dtype"],
                             torch.bfloat16)
            self.assertEqual(original_calls, [])
            kimodo_generate._patch_llm2vec_loading("full", "cpu")
            self.assertIs(loader.from_pretrained, current_loader)
            self.assertIs(current_loader(
                base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1]), encoder)
            self.assertEqual(len(original_calls), 1)

    def test_parking_change_refreshes_disabled_or_replaced_prompt_cache(self):
        inner = TinyResidentEncoder()
        inner._kimodo_prompt_cache_key = {"precision": "nf4"}
        encoder = kimodo_generate._CachedTextEncoder(inner, "cuda:0")
        encoder._disk_cache_path = "old_cache.pt"
        encoder._embedding_cache["old_prompt"] = object()
        with (
            patch.object(kimodo_generate, "_resolve_text_encoding_cache_file",
                         return_value=None) as resolve_path,
            patch.object(kimodo_generate, "_load_text_encoding_cache",
                         return_value={}) as load_cache,
            patch.object(kimodo_generate, "_trim_gpu_allocator"),
        ):
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:0", False))
            self.assertIsNone(encoder._disk_cache_path)
            self.assertEqual(encoder._embedding_cache, {})
            load_cache.assert_called_once_with(None)
            resolve_path.return_value = "new_cache.pt"
            expected_cache = {"new_prompt": object()}
            load_cache.return_value = expected_cache
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:0", True))
            self.assertEqual(encoder._disk_cache_path, "new_cache.pt")
            self.assertIs(encoder._embedding_cache, expected_cache)
            load_cache.assert_called_with("new_cache.pt")

    def test_cached_model_refreshes_prompt_cache_without_placement_change(self):
        inner = TinyResidentEncoder()
        inner._kimodo_prompt_cache_key = {"precision": "nf4"}
        encoder = kimodo_generate._CachedTextEncoder(inner, "cpu")
        encoder._disk_cache_path = "old_cache.pt"
        model = types.SimpleNamespace(text_encoder=encoder, skeleton=object())
        state = types.SimpleNamespace(
            model_cache=(model, 30, "cuda:0"), loaded_device="cuda:0",
            loaded_text_encoder_device="cpu", loaded_text_encoder_parked=False,
            loaded_text_encoder_precision="nf4")
        with (
            patch.object(kimodo_generate, "_get_persistent_state", return_value=state),
            patch.object(kimodo_generate, "_get_device", return_value="cuda:0"),
            patch.object(kimodo_generate, "_normalize_cached_cuda_placement"),
            patch.object(kimodo_generate, "_get_text_encoder_device", return_value="cpu"),
            patch.object(kimodo_generate, "_resolve_text_encoding_cache_file",
                         return_value=None) as resolve_path,
            patch.object(kimodo_generate, "_ensure_native_soma30_buffers"),
            patch.object(kimodo_generate, "_load_model_with_progress",
                         side_effect=AssertionError("Unexpected model reload")),
        ):
            self.assertIs(kimodo_generate._get_model(text_encoder_precision="nf4")[0], model)
            self.assertIsNone(encoder._disk_cache_path)
            resolve_path.return_value = "new_cache.pt"
            self.assertIs(kimodo_generate._get_model(text_encoder_precision="nf4")[0], model)
            self.assertEqual(encoder._disk_cache_path, "new_cache.pt")
        self.assertEqual(inner.moves, [])

    def test_loaded_cache_pins_identity_before_first_prompt_cache_lookup(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        identity = {"precision": "nf4", "weights_sha": "revision_a"}
        loaded = nn.Linear(16, 8)
        loader = type("TestLoader", (), {"from_pretrained": staticmethod(lambda: None)})
        with (
            patch.object(llm2vec_module, "LLM2Vec", loader),
            patch.object(kimodo_nf4, "load_nf4_llm2vec", return_value=loaded),
            patch.object(kimodo_generate, "_text_encoder_cache_root", return_value="cache"),
            patch.object(kimodo_generate, "_build_complete_cache_key",
                         side_effect=AssertionError("Resident identity must not be resampled")),
        ):
            kimodo_generate._patch_llm2vec_loading("nf4", "cpu", "weights", identity, True)
            encoder = loader.from_pretrained(
                base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1])
            outer = types.SimpleNamespace(model=encoder)
            cache_path = kimodo_generate._resolve_text_encoding_cache_file(outer, "cpu")
            self.assertIsNotNone(cache_path)
            self.assertEqual(outer._kimodo_prompt_cache_key, identity)
            identity["weights_sha"] = "revision_b"
            self.assertEqual(outer._kimodo_prompt_cache_key["weights_sha"], "revision_a")

    def test_local_encoder_override_disables_shared_cache_identity(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        loaded = nn.Linear(16, 8)
        loader = type("TestLoader", (), {
            "from_pretrained": staticmethod(lambda **kwargs: loaded)})
        with (
            patch.dict(kimodo_generate.os.environ, {"TEXT_ENCODERS_DIR": "custom_weights"}),
            patch.object(llm2vec_module, "LLM2Vec", loader),
            patch.object(kimodo_generate, "_build_complete_cache_key") as build_key,
            patch.object(kimodo_nf4, "load_nf4_llm2vec") as load_cache,
            patch.object(kimodo_generate, "_quantize_encoder_with_kimodo_nf4",
                         side_effect=lambda encoder, pending: encoder),
        ):
            self.assertEqual(kimodo_generate._resolve_text_encoder_cache("nf4", "cpu"),
                             (None, None))
            kimodo_generate._patch_llm2vec_loading("nf4", "cpu", "shared_cache", {}, True)
            encoder = loader.from_pretrained(
                base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1])
            self.assertIs(encoder, loaded)
            self.assertIsNone(encoder._kimodo_prompt_cache_key)
            build_key.assert_not_called()
            load_cache.assert_not_called()

    def test_failed_alternate_cache_is_rebuilt_and_reused(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root:
            original_key = {"precision": "nf4", "weights_sha": "revision_a",
                            "compute_dtype": "float32"}
            requested_key = dict(original_key, compute_dtype="bfloat16")
            alternate_dir = Path(root) / kimodo_generate._cache_key_digest(original_key)
            requested_dir = Path(root) / kimodo_generate._cache_key_digest(requested_key)
            loaded = KimodoNF4Tests.make_cache(self, str(alternate_dir))
            loaded.tokenizer = PreTrainedTokenizerFast.from_pretrained(alternate_dir)
            loader = type("TestLoader", (TinyWrapper,), {
                "from_pretrained": staticmethod(lambda **kwargs: loaded)})
            quantizations = []

            def quantize(encoder, pending):
                quantizations.append(pending["cache_key"])
                self.assertEqual(Path(pending["cache_dir"]), requested_dir)
                kimodo_generate._write_kimodo_nf4_cache(
                    encoder, ["projection"], torch.bfloat16, pending, None)
                return encoder

            with (
                patch.object(llm2vec_module, "LLM2Vec", loader),
                patch.object(kimodo_generate, "_build_complete_cache_key",
                             return_value=requested_key),
                patch.object(kimodo_generate, "_text_encoder_cache_root", return_value=root),
                patch.object(kimodo_generate, "_text_encoder_cache_has_room", return_value=True),
                patch.object(kimodo_generate, "_quantize_encoder_with_kimodo_nf4", new=quantize),
            ):
                kimodo_generate._patch_llm2vec_loading(
                    "nf4", "cuda:0", str(alternate_dir), original_key, True)
                arguments = {
                    "base_model_name_or_path": kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                    "peft_model_name_or_path": kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1],
                }
                with patch.object(kimodo_nf4, "load_nf4_llm2vec",
                                  side_effect=ValueError("Damaged cache")):
                    self.assertIs(loader.from_pretrained(**arguments), loaded)
                self.assertTrue(kimodo_generate._text_encoder_cache_is_valid(
                    str(requested_dir), requested_key))
                cache_dir, cache_key = kimodo_generate._resolve_text_encoder_cache("nf4", "cuda:0")
                kimodo_generate._patch_llm2vec_loading("nf4", "cuda:0", cache_dir, cache_key, True)
                reloaded = loader.from_pretrained(**arguments)
                self.assertEqual(reloaded.model.projection.compute_dtype, torch.bfloat16)
                torch.testing.assert_close(reloaded.model.projection.packed_weight,
                                           loaded.model.projection.packed_weight, rtol=0, atol=0)
                self.assertEqual(quantizations, [requested_key])

    def test_original_load_disables_caches_when_snapshot_identity_changes(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        original_key = {"precision": "nf4", "weights_sha": "revision_a",
                        "compute_dtype": "float32"}
        changed_key = dict(original_key, weights_sha="revision_b")
        for before_key, after_key, expected_identity, expected_directory in (
                (original_key, original_key, original_key, "weights"),
                (original_key, changed_key, None, None),
                (changed_key, changed_key, changed_key, None)):
            with self.subTest(before=before_key, after=after_key):
                loaded = TinyWrapper(nn.Linear(16, 8))
                loader = type("TestLoader", (), {
                    "from_pretrained": staticmethod(lambda **kwargs: loaded)})

                def quantize(encoder, pending):
                    self.assertEqual(pending["cache_dir"], expected_directory)
                    return encoder

                with (
                    patch.object(llm2vec_module, "LLM2Vec", loader),
                    patch.object(kimodo_generate, "_build_complete_cache_key",
                                 side_effect=[before_key, after_key]),
                    patch.object(kimodo_generate, "_quantize_encoder_with_kimodo_nf4",
                                 new=quantize),
                ):
                    kimodo_generate._patch_llm2vec_loading(
                        "nf4", "cpu", "weights", original_key)
                    encoder = loader.from_pretrained(
                        base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                        peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1])
                    self.assertEqual(encoder._kimodo_prompt_cache_key, expected_identity)

    # A cold load has no cache key until its download lands, so it must key itself afterwards and write the cache.
    # A repo cached beforehand that resolves to another snapshot after the load, or unreadable snapshots, write none.
    def test_cold_load_keys_and_writes_cache_after_download(self):
        import kimodo.model.llm2vec.llm2vec as llm2vec_module

        downloaded_key = {"precision": "nf4", "weights_sha": "revision_a",
                          "compute_dtype": "float32"}
        downloaded_shas = ("base_a", "supervised_a", "revision_a")
        for cached_shas, expect_cache in (
                ((None, None, None), True),
                (("base_a", None, None), True),
                (("base_b", None, None), False),
                (OSError("Unreadable snapshot"), False)):
            with (
                self.subTest(cached_shas=cached_shas),
                tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root,
                tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as fixture_dir,
            ):
                loaded = KimodoNF4Tests.make_cache(self, fixture_dir)
                loaded.tokenizer = PreTrainedTokenizerFast.from_pretrained(fixture_dir)
                downloads = []

                def download(**kwargs):
                    downloads.append(kwargs)
                    return loaded

                loader = type("TestLoader", (TinyWrapper,), {
                    "from_pretrained": staticmethod(download)})

                def read_shas(shas):
                    if isinstance(shas, Exception):
                        raise shas
                    return shas

                def quantize(encoder, pending):
                    kimodo_generate._write_kimodo_nf4_cache(
                        encoder, ["projection"], torch.float32, pending, None)
                    return encoder

                with (
                    patch.object(llm2vec_module, "LLM2Vec", loader),
                    patch.object(kimodo_generate, "_text_encoder_snapshot_shas",
                                 side_effect=lambda: read_shas(
                                     downloaded_shas if downloads else cached_shas)),
                    patch.object(kimodo_generate, "_build_complete_cache_key",
                                 side_effect=lambda *arguments: (
                                     dict(downloaded_key) if downloads else None)),
                    patch.object(kimodo_generate, "_text_encoder_cache_root", return_value=root),
                    patch.object(kimodo_generate, "_text_encoder_cache_has_room", return_value=True),
                    patch.object(kimodo_generate, "_quantize_encoder_with_kimodo_nf4", new=quantize),
                ):
                    cache_dir, cache_key = kimodo_generate._resolve_text_encoder_cache("nf4", "cpu")
                    self.assertEqual((cache_dir, cache_key), (None, None))
                    kimodo_generate._patch_llm2vec_loading("nf4", "cpu", cache_dir, cache_key, False)
                    encoder = loader.from_pretrained(
                        base_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[0],
                        peft_model_name_or_path=kimodo_generate._TEXT_ENCODER_ADAPTER_REPOS[1])
                    downloaded_dir = Path(root) / kimodo_generate._cache_key_digest(downloaded_key)
                    self.assertEqual(len(downloads), 1)
                    self.assertEqual(encoder._kimodo_prompt_cache_key,
                                     downloaded_key if expect_cache else None)
                    self.assertEqual(kimodo_generate._text_encoder_cache_is_valid(
                        str(downloaded_dir), downloaded_key), expect_cache)

    def test_prompt_cache_identity_stays_with_resident_weights(self):
        inner = TinyResidentEncoder()
        inner.model.add_module("embedding", nn.Embedding(8, 16))
        original_key = {"precision": "nf4", "weights_sha": "revision_a",
                        "compute_dtype": "float32"}
        inner.model._kimodo_prompt_cache_key = dict(original_key)
        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root:
            with (
                patch.object(kimodo_generate, "_text_encoder_cache_root",
                             return_value=root) as cache_root,
                patch.object(kimodo_generate, "_build_complete_cache_key",
                             return_value=original_key) as build_key,
                patch.object(kimodo_generate, "_trim_gpu_allocator"),
            ):
                cache_root.return_value = None
                self.assertIsNone(kimodo_generate._resolve_text_encoding_cache_file(
                    inner, "cpu"))
                build_key.return_value = dict(original_key, weights_sha="revision_b")
                cache_root.return_value = root
                cpu_path = kimodo_generate._resolve_text_encoding_cache_file(
                    inner, "cpu")
                encoder = kimodo_generate._CachedTextEncoder(
                    inner, "cpu", cpu_path, park_on_cpu=False)
                build_key.return_value = dict(original_key, weights_sha="revision_b")
                self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                    encoder, "cuda:0", False))
                expected_key = dict(
                    original_key, compute_dtype="bfloat16",
                    encodings_version=kimodo_generate._TEXT_ENCODING_CACHE_VERSION,
                    storage_dtype=kimodo_generate._text_encoder_storage_dtype(inner))
                expected_name = (
                    f"kimodo_encodings_{kimodo_generate._cache_key_digest(expected_key)}.pt")
                self.assertEqual(Path(encoder._disk_cache_path).name, expected_name)
                build_key.assert_not_called()
                self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                    encoder, "cpu", False))
                self.assertEqual(encoder._disk_cache_path, cpu_path)
                legacy_encoder = kimodo_generate._CachedTextEncoder(
                    TinyResidentEncoder(), "cpu", cpu_path, park_on_cpu=False)
                self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                    legacy_encoder, "cuda:0", False))
                self.assertIsNone(legacy_encoder._disk_cache_path)
                build_key.assert_not_called()

    def test_proxy_upgrade_preserves_inactive_arithmetic_cache(self):
        legacy_type = type("_CachedTextEncoder", (), {})
        legacy = legacy_type()
        legacy._inner = TinyResidentEncoder()
        legacy._disk_cache_path = None
        legacy._embedding_cache = {}
        inactive_cache = {("list", ("walk",)): (torch.ones(1, 1, 8), [1])}
        legacy._arithmetic_cache_states = {
            "float32": (None, inactive_cache, {}, {})}
        model = types.SimpleNamespace(text_encoder=legacy)
        kimodo_generate._install_cached_text_encoder(model, "cuda:0", False)
        self.assertIsInstance(model.text_encoder, kimodo_generate._CachedTextEncoder)
        with (
            patch.object(kimodo_generate, "_text_encoder_cache_root", return_value=None),
            patch.object(kimodo_generate, "_trim_gpu_allocator"),
        ):
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                model.text_encoder, "cpu", False))
        self.assertIs(model.text_encoder._embedding_cache, inactive_cache)

    def test_legacy_proxy_transfer_preserves_memory_cache_without_disk_identity(self):
        legacy = type("_CachedTextEncoder", (), {})()
        legacy._inner = TinyResidentEncoder()
        legacy._compute_device = "cpu"
        legacy._disk_cache_path = "legacy_encodings.pt"
        encoded_text = torch.arange(8, dtype=torch.float32)
        legacy._embedding_cache = {("str", "walk"): (encoded_text, 1)}
        model = types.SimpleNamespace(text_encoder=legacy)
        with (
            patch.object(kimodo_generate, "_text_encoder_cache_root",
                         return_value="changed_cache_root"),
            patch.object(kimodo_generate, "_trim_gpu_allocator"),
            patch.object(kimodo_generate, "_build_complete_cache_key") as build_key,
        ):
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                legacy, "cuda:0", False))
            kimodo_generate._install_cached_text_encoder(model, "cuda:0", False)
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                model.text_encoder, "cpu", False))
            build_key.assert_not_called()
        self.assertIsNone(model.text_encoder._disk_cache_path)
        restored, lengths = model.text_encoder._embedding_cache[("list", ("walk",))]
        torch.testing.assert_close(restored, encoded_text.unsqueeze(0))
        self.assertEqual(lengths, [1])

    def test_resident_gpu_switch_releases_previous_allocator(self):
        encoder = kimodo_generate._CachedTextEncoder(
            TinyResidentEncoder(), "cuda:0", park_on_cpu=False)
        with (
            patch.object(kimodo_generate, "_text_encoder_cache_root", return_value=None),
            patch.object(kimodo_generate, "_trim_gpu_allocator") as trim,
        ):
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:1", False))
            trim.assert_called_once_with("cuda:0")
            trim.reset_mock()
            self.assertTrue(kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:1", False))
            trim.assert_not_called()

    def test_nf4_placement_reports_transfer_progress(self):
        inner = TinyResidentEncoder()
        encoder = kimodo_generate._CachedTextEncoder(inner, "cpu", park_on_cpu=False)
        fractions = []
        statuses = []
        details = []
        with patch.object(kimodo_generate, "_resolve_text_encoding_cache_file",
                          return_value=None):
            reused = kimodo_generate._reuse_nf4_text_encoder(
                encoder, "cuda:0", True, fractions.append,
                statuses.append, details.append)
        self.assertTrue(reused)
        self.assertEqual(fractions[0], 0.0)
        self.assertEqual(fractions[-1], 1.0)
        self.assertEqual(fractions, sorted(fractions))
        self.assertEqual(statuses, [kimodo_generate.KIMODO_STATUS_LOADING_TEXT_ENCODER])
        self.assertTrue(details[0])
        self.assertEqual(inner.moves, ["cpu"])

    def test_cache_resolver_rejects_legacy_precision_artifacts(self):
        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root:
            requested_key = {
                "format_version": kimodo_generate._TEXT_ENCODER_CACHE_VERSION,
                "precision": "nf4", "compute_dtype": "bfloat16",
                "weights_sha": "current_weights",
            }
            legacy_key = dict(requested_key, format_version=3,
                              compute_dtype="float32")
            legacy_dir = Path(root) / kimodo_generate._cache_key_digest(legacy_key)
            legacy_dir.mkdir()
            (legacy_dir / "weights.bin").write_bytes(b"nf4")
            (legacy_dir / kimodo_generate._TEXT_ENCODER_CACHE_MANIFEST).write_text(
                json.dumps({"key": legacy_key, "files": {"weights.bin": 3}}))
            with (
                patch.object(kimodo_generate, "_text_encoder_cache_root",
                             return_value=root),
                patch.object(kimodo_generate, "_build_complete_cache_key",
                             return_value=requested_key),
            ):
                cache_dir, cache_key = kimodo_generate._resolve_text_encoder_cache(
                    "nf4", "cuda:0")
            self.assertNotEqual(Path(cache_dir), legacy_dir)
            self.assertEqual(cache_key, requested_key)

    def test_prompt_cache_loader_rejects_unpooled_or_mixed_embeddings(self):
        with tempfile.TemporaryDirectory(prefix="kimodo_nf4_test_") as root:
            cache_path = str(Path(root) / "kimodo_encodings_test.pt")

            def load_entries(entries):
                torch.save(
                    {"version": kimodo_generate._TEXT_ENCODING_CACHE_VERSION,
                     "entries": entries},
                    cache_path)
                return kimodo_generate._load_text_encoding_cache(
                    cache_path, report_unusable=True)

            pooled_entry = ["list", ["walk"], torch.ones(1, 1, 8), [1]]
            cache = load_entries([pooled_entry])
            self.assertEqual(list(cache), [("list", ("walk",))])
            self.assertEqual(tuple(cache[("list", ("walk",))][0].shape), (1, 1, 8))
            self.assertIsNone(load_entries(
                [["list", ["run"], torch.ones(1, 2, 8), [1]]]))
            self.assertIsNone(load_entries(
                [pooled_entry, ["list", ["run"], torch.ones(1, 1, 4), [1]]]))

    def test_cuda_probe_falls_back_only_on_compatibility_errors(self):
        for message, falls_back in (
                ("CUDA error: operation not supported", True),
                ("CUDA out of memory", False)):
            state = types.SimpleNamespace()
            with (
                self.subTest(message=message),
                patch.object(kimodo_generate, "_get_persistent_state",
                             return_value=state),
                patch.object(torch.cuda, "is_available", return_value=True),
                patch.object(torch.cuda, "device_count", return_value=1),
                patch.object(torch.cuda, "current_device", return_value=0),
                patch.object(torch.cuda, "get_device_name", return_value="Test GPU"),
                patch.object(torch.cuda, "get_device_capability", return_value=(9, 0)),
                patch.object(torch, "ones", side_effect=RuntimeError(message)) as probe,
            ):
                if falls_back:
                    self.assertFalse(kimodo_generate._is_cuda_usable())
                    self.assertFalse(kimodo_generate._is_cuda_usable())
                    self.assertEqual(probe.call_count, 1)
                else:
                    with self.assertRaisesRegex(RuntimeError, message):
                        kimodo_generate._is_cuda_usable()
                    self.assertEqual(state.cuda_compatibility, {})

    # Creates a valid tiny NF4 cache, then independently corrupts its format version, block size, and shard list.


if __name__ == "__main__":
    unittest.main()
