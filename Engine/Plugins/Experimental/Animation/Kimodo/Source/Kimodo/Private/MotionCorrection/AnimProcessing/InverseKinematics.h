// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - Joint index parameters changed from uint32 to int32 to match the parent array and TArray indexing.
// - Renamed the abbreviated parameters and documented that Weight is reserved.

#pragma once

#include "CoreMinimal.h"

namespace UE::Kimodo::IK
{
	// Bends the two bones above JointIndex so that the joint reaches Target. HintOffset biases the bend plane.
	// Weight is reserved: every caller passes 1, and the solver only blends toward Target with it.
	void TwoBoneIK(TArray<FTransform3f>& InOutPose,
	               const FTransform3f& RootTransform,
	               int32 JointIndex,
	               float Weight,
	               const FVector3f& Target,
	               const TArray<int32>& JointParents,
	               const FVector3f& HintOffset = FVector3f::ZeroVector);

	// Rotates the parent of JointIndex so that the joint reaches Target.
	// Weight is reserved: every caller passes 1, which makes the blend toward the solved rotation a no-op.
	void OneBoneIK(TArray<FTransform3f>& InOutPose,
	               const FTransform3f& RootTransform,
	               int32 JointIndex,
	               float Weight,
	               const FVector3f& Target,
	               const TArray<int32>& JointParents);
} // namespace UE::Kimodo::IK
