# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import math
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np
import torch

plugin_root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(plugin_root / "Content" / "Python" / "kimodo"))
import kimodo_generate
from kimodo_generate import (
    _blend_trajectory_to_pose_constraints as blend_trajectory,
)
from kimodo.constraints import Root2DConstraintSet


class ModelInputsCaptured(Exception):
    pass


class CapturingModel:
    def __init__(self, skeleton):
        self.skeleton = skeleton
        self.arguments = None

    def __call__(self, *arguments, **keyword_arguments):
        self.arguments = keyword_arguments
        raise ModelInputsCaptured()


class KimodoTrajectoryTargetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.skeleton = kimodo_generate.SOMASkeleton30()

    def make_trajectory(self, num_frames=61):
        phase = torch.linspace(0.0, 1.0, num_frames)
        positions = torch.stack(
            (phase * 4.0, torch.sin(phase * math.pi)), dim=-1
        )
        heading = torch.stack((torch.cos(phase), torch.sin(phase)), dim=-1)
        return Root2DConstraintSet(
            self.skeleton, torch.arange(num_frames), positions,
            global_root_heading=heading,
        )

    def make_target(
        self, trajectory, frame, offset=(2.0, -1.0), yaw_offset=0.8
    ):
        heading = trajectory.global_root_heading[frame]
        yaw = torch.atan2(heading[1], heading[0]) + yaw_offset
        return Root2DConstraintSet(
            self.skeleton, torch.tensor([frame]),
            trajectory.smooth_root_2d[frame:frame + 1] + torch.tensor(offset),
            global_root_heading=torch.stack(
                (torch.cos(yaw), torch.sin(yaw))
            )[None],
        )

    # 1. Displace a target at frame 30 and blend it into a 61-frame trajectory.
    # 2. Verify exact target position and heading, fixed endpoints, and smooth neighboring offsets.
    # 3. Verify that the input trajectory is unchanged.
    def test_displaced_target_blends_without_moving_endpoints(self):
        trajectory = self.make_trajectory()
        original_positions = trajectory.smooth_root_2d.clone()
        target = self.make_target(trajectory, 30)
        corrected = blend_trajectory(trajectory, [target])
        torch.testing.assert_close(
            corrected.smooth_root_2d[30],
            target.smooth_root_2d[0],
        )
        torch.testing.assert_close(
            corrected.global_root_heading[30],
            target.global_root_heading[0],
        )
        torch.testing.assert_close(
            corrected.smooth_root_2d[[0, 60]],
            original_positions[[0, 60]],
        )
        torch.testing.assert_close(corrected.global_root_heading[[0, 60]],
                                   trajectory.global_root_heading[[0, 60]])
        offsets = corrected.smooth_root_2d - original_positions
        torch.testing.assert_close(offsets[15], torch.tensor([1.0, -0.5]))
        self.assertLess(
            float(torch.linalg.vector_norm(offsets[29] - offsets[30])),
            0.01,
        )
        self.assertLess(
            float(torch.linalg.vector_norm(offsets[31] - offsets[30])),
            0.01,
        )
        torch.testing.assert_close(
            trajectory.smooth_root_2d,
            original_positions,
        )

    # 1. Supply reversed and duplicate targets with headings on either side of 180 degrees.
    # 2. Verify both targets are met and the intervening heading takes the short rotation.
    def test_multiple_targets_cross_heading_wrap_without_a_full_turn(self):
        trajectory = self.make_trajectory()
        first = self.make_target(
            trajectory,
            20,
            yaw_offset=math.radians(179.0),
        )
        second = self.make_target(
            trajectory, 40, offset=(-1.0, 2.0),
            yaw_offset=math.radians(-179.0),
        )
        corrected = blend_trajectory(trajectory, [second, first, first])
        for target in (first, second):
            frame = int(target.frame_indices[0])
            torch.testing.assert_close(
                corrected.smooth_root_2d[frame],
                target.smooth_root_2d[0],
            )
            torch.testing.assert_close(
                corrected.global_root_heading[frame],
                target.global_root_heading[0],
            )
        heading_dot = (
            corrected.global_root_heading[30]
            * trajectory.global_root_heading[30]
        ).sum()
        self.assertLess(float(heading_dot), -0.999)

    # 1. Blend targets at the first and last frames and into a single-frame trajectory.
    # 2. Verify exact target position and heading in each case.
    def test_endpoint_and_single_frame_targets_are_exact(self):
        for num_frames, frame in ((61, 0), (61, 60), (1, 0)):
            with self.subTest(num_frames=num_frames, frame=frame):
                trajectory = self.make_trajectory(num_frames)
                target = self.make_target(trajectory, frame)
                corrected = blend_trajectory(trajectory, [target])
                torch.testing.assert_close(
                    corrected.smooth_root_2d[frame],
                    target.smooth_root_2d[0],
                )
                torch.testing.assert_close(
                    corrected.global_root_heading[frame],
                    target.global_root_heading[0],
                )

    # 1. Blend a trajectory with an empty target list.
    # 2. Verify that the same trajectory object is returned.
    def test_no_targets_preserves_trajectory(self):
        trajectory = self.make_trajectory()
        self.assertIs(blend_trajectory(trajectory, []), trajectory)

    def capture_generation(
        self, frame=30, effector=False, use_trajectory=True
    ):
        trajectory = self.make_trajectory()
        target = self.make_target(trajectory, frame)
        heading = target.global_root_heading[0]
        target_yaw = float(torch.atan2(heading[1], heading[0]))
        rotation = np.array([
            [math.cos(target_yaw), 0.0, math.sin(target_yaw)],
            [0.0, 1.0, 0.0],
            [-math.sin(target_yaw), 0.0, math.cos(target_yaw)],
        ], dtype=np.float32)
        pose = self.skeleton.neutral_joints.numpy() @ rotation.T
        pose[:, [0, 2]] += target.smooth_root_2d[0].numpy()
        positions = np.zeros((61, 3), dtype=np.float32)
        positions[:, [0, 2]] = trajectory.smooth_root_2d.numpy()
        yaw = np.linspace(0.0, 1.0, 61, dtype=np.float32)
        orientations = np.zeros((61, 4), dtype=np.float32)
        orientations[:, 0] = np.cos(yaw / 2.0)
        orientations[:, 2] = np.sin(yaw / 2.0)
        request = {
            "num_frames": 61,
            "description": "walk",
            "use_trajectory": use_trajectory,
            "trajectory_positions": (
                positions.ravel().tolist() if use_trajectory else []
            ),
            "trajectory_orientations": (
                orientations.ravel().tolist() if use_trajectory else []
            ),
            "target_pose_frame_indices": [frame],
            "target_pose_bone_names": self.skeleton.bone_order_names,
            "target_pose_positions": pose.ravel().tolist(),
            "target_pose_fullbody_flags": [0 if effector else 1],
            "target_effector_frame_indices": [frame] if effector else [],
            "target_effector_names": ["LeftHand"] if effector else [],
        }
        model = CapturingModel(self.skeleton)
        with (
            patch.object(
                kimodo_generate, "_check_huggingface_token",
                return_value=(0, ""),
            ),
            patch.object(
                kimodo_generate, "_get_model", return_value=(model, 30, "cpu")
            ),
        ):
            with self.assertRaises(ModelInputsCaptured):
                kimodo_generate._infer_only_impl(request)
        return trajectory, model.arguments

    # 1. Capture generation inputs with full-pose and effector targets separately.
    # 2. Verify that the target frame is sparse and removed from the trajectory constraint.
    # 3. Check that adjacent trajectory frames converge to the target root offset.
    def test_generation_blends_pose_and_effector_roots(self):
        for effector in (False, True):
            with self.subTest(effector=effector):
                original, arguments = self.capture_generation(
                    effector=effector,
                )
                trajectory, target = arguments["constraint_lst"]
                self.assertNotIn(30, trajectory.frame_indices.tolist())
                self.assertEqual(target.frame_indices.tolist(), [30])
                for frame in (29, 31):
                    row = int(
                        torch.searchsorted(trajectory.frame_indices, frame),
                    )
                    actual_offset = (
                        trajectory.smooth_root_2d[row]
                        - original.smooth_root_2d[frame]
                    )
                    expected_offset = (
                        target.smooth_root_2d[0] - original.smooth_root_2d[30]
                    )
                    error = torch.linalg.vector_norm(
                        actual_offset - expected_offset
                    )
                    self.assertLess(float(error), 0.01)

    # 1. Capture generation with a target on frame zero.
    # 2. Verify that the initial heading angle matches that target's heading.
    def test_generation_initial_heading_agrees_with_frame_zero_target(self):
        _, arguments = self.capture_generation(frame=0)
        target = arguments["constraint_lst"][-1]
        heading = target.global_root_heading[0]
        expected = float(torch.atan2(heading[1], heading[0]))
        self.assertAlmostEqual(
            arguments["first_heading_angle"],
            expected,
            places=5,
        )

    # 1. Capture generation with trajectory following disabled.
    # 2. Verify that only the authored sparse target remains.
    def test_nontrajectory_generation_keeps_sparse_targets(self):
        _, arguments = self.capture_generation(use_trajectory=False)
        self.assertEqual(len(arguments["constraint_lst"]), 1)
        self.assertEqual(
            arguments["constraint_lst"][0].frame_indices.tolist(),
            [30],
        )

if __name__ == "__main__":
    unittest.main()
