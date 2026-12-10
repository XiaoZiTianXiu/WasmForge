// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

// Epic modifications to the vendored NVIDIA motion correction port:
// - FContactInfo::JointIndex now defaults to INDEX_NONE so SetNum does not leave it uninitialized.

#pragma once

#include "CoreMinimal.h"

namespace UE::Kimodo::Animation
{
	enum class EIKType : uint8
	{
		OneBone,
		TwoBone
	};

	FTransform3f JointLocalToGlobal(const TArray<int32>& JointParents,
	                                int32 Index,
	                                const TArray<FTransform3f>& LocalPose,
	                                const FTransform3f& RootTx = FTransform3f::Identity);

	struct FContactInfo
	{
		// index IK contact joint:
		int32 JointIndex = INDEX_NONE;
		// mask indicating which frames are in contact:
		TArray<float> ContactMask;
		// contact type:
		EIKType ContactType = EIKType::TwoBone;

		// Extra info for TwoBoneIK
		FVector3f HintOffset = FVector3f::ZeroVector;

		float MinHeight = 0.0f;
	};

	void CorrectMotion(TArray<TArray<FTransform3f>>& Poses,
	                   const TArray<TArray<FTransform3f>>& TargetPoses,
	                   const TArray<float>& Mask,
	                   const TArray<float>& RootMask,
	                   const TArray<FContactInfo>& Contacts,
	                   const TArray<FContactInfo>& EndEffectorPins,
	                   const TArray<int32>& JointParents,
	                   const TArray<FTransform3f>& DefaultPose,
	                   float ContactThreshold,
	                   float RootMargin,
	                   bool bHasDoubleAnkleJoints);
} // namespace UE::Kimodo::Animation
