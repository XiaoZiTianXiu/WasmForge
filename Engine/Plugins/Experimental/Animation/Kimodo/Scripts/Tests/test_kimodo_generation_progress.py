# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import sys
import unittest
from pathlib import Path

import torch
from torch import nn

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Content" / "Python" / "kimodo"))
import kimodo_generate


class TinyDecoderLayer(nn.Module):
    def forward(self, values):
        return values + 1.0


class TinyTransformer(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.ModuleList([TinyDecoderLayer(), TinyDecoderLayer()])

    def forward(self, values):
        for layer in self.layers:
            values = layer(values)
        return values


class TinyTextEncoder:
    def __init__(self):
        self.model = TinyTransformer()


class TinyCachedTextEncoder:
    def __init__(self):
        self._inner = TinyTextEncoder()


class KimodoGenerationProgressTest(unittest.TestCase):
    # 1. Install progress hooks on a tiny two-layer encoder and run two encoding calls.
    # 2. Verify quarter-step progress through completion and remove the hooks.
    def test_text_encoding_reports_decoder_layer_progress(self):
        text_encoder = TinyCachedTextEncoder()
        progress = []
        hook_handles = kimodo_generate._install_text_encoding_progress_hooks(
            text_encoder, 2, progress.append)
        try:
            text_encoder._inner.model(torch.zeros(1))
            text_encoder._inner.model(torch.zeros(1))
        finally:
            for hook_handle in hook_handles:
                hook_handle.remove()

        self.assertEqual(progress, [0.25, 0.5, 0.75, 1.0])

    # 1. Install encoder progress hooks and process four variations in one batch.
    # 2. Verify half-step and complete progress without counting each variation as another call.
    def test_batched_variations_complete_in_one_encoder_call(self):
        text_encoder = TinyCachedTextEncoder()
        progress = []
        hook_handles = kimodo_generate._install_text_encoding_progress_hooks(
            text_encoder, 1, progress.append)
        try:
            text_encoder._inner.model(torch.zeros(4, 1))
        finally:
            for hook_handle in hook_handles:
                hook_handle.remove()

        self.assertEqual(progress, [0.5, 1.0])

    # 1. Track a two segment request on a tiny encoder with two layers, encoding and denoising two
    #    steps per segment in the order Kimodo's multi prompt generation runs them.
    # 2. Verify every report moves forward, the second encode continues where the first denoise
    #    ended, the request completes at 1.0, and the status alternates between encoding and none.
    # 3. Remove the hooks.
    def test_inference_progress_is_monotonic_across_segments(self):
        text_encoder = TinyCachedTextEncoder()
        progress = []
        status_codes = []
        inference_progress = kimodo_generate._WorkerInferenceProgress(
            total_segments=2,
            progress_cb=progress.append,
            cancel_cb=None,
            status_code_cb=status_codes.append)
        hook_handles = inference_progress.install_text_encoding_hooks(text_encoder)
        try:
            for _ in range(2):
                text_encoder._inner.model(torch.zeros(1))
                self.assertEqual(list(inference_progress([1, 0])), [1, 0])
        finally:
            for hook_handle in hook_handles:
                hook_handle.remove()

        expected_progress = [0.05, 0.1, 0.3, 0.5, 0.55, 0.6, 0.8, 1.0]
        self.assertEqual(len(progress), len(expected_progress))
        for reported, expected in zip(progress, expected_progress):
            self.assertAlmostEqual(reported, expected)
        self.assertEqual(progress, sorted(progress))
        self.assertEqual(
            status_codes,
            [
                kimodo_generate.KIMODO_STATUS_ENCODING_TEXT,
                kimodo_generate.KIMODO_STATUS_NONE,
                kimodo_generate.KIMODO_STATUS_ENCODING_TEXT,
                kimodo_generate.KIMODO_STATUS_NONE,
            ])

    # 1. Track a single segment request whose text encode is a cache hit, so no layer hooks fire.
    # 2. Verify the encode share completes when denoising starts and the steps fill the rest.
    def test_cached_text_encoding_completes_its_share_at_denoising_start(self):
        progress = []
        inference_progress = kimodo_generate._WorkerInferenceProgress(
            total_segments=1,
            progress_cb=progress.append,
            cancel_cb=None)

        self.assertEqual(list(inference_progress([1, 0])), [1, 0])
        expected_progress = [0.2, 0.6, 1.0]
        self.assertEqual(len(progress), len(expected_progress))
        for reported, expected in zip(progress, expected_progress):
            self.assertAlmostEqual(reported, expected)

    # 1. Track a request whose cancel callback reports a cancellation.
    # 2. Verify both a text encoder layer and a denoising step raise the cancellation exception.
    # 3. Remove the hooks.
    def test_inference_progress_polls_cancellation(self):
        text_encoder = TinyCachedTextEncoder()
        inference_progress = kimodo_generate._WorkerInferenceProgress(
            total_segments=1,
            progress_cb=None,
            cancel_cb=lambda: True)
        hook_handles = inference_progress.install_text_encoding_hooks(text_encoder)
        try:
            with self.assertRaises(kimodo_generate._GenerationCancelled):
                text_encoder._inner.model(torch.zeros(1))
            with self.assertRaises(kimodo_generate._GenerationCancelled):
                list(inference_progress([1, 0]))
        finally:
            for hook_handle in hook_handles:
                hook_handle.remove()


if __name__ == "__main__":
    unittest.main()
