// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
 * SPDX-FileCopyrightText: Copyright (c) 2026 NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 *
 * Original code modified by Epic Games, Inc.
 */

#pragma once

#include "HAL/Platform.h"

// All data is in Kimodo's Y-up, meters frame (no UE conversion here). RootTranslations and
// JointRotations are modified in place. Returns false for invalid input without modifying either array.
namespace UE::Kimodo::KimodoMotionCorrection
{
	KIMODO_API bool CorrectMotion(float* RootTranslations,
	                   int32 RootTranslationsNum,
	                   float* JointRotations,
	                   int32 JointRotationsNum,
	                   const float* RootTranslationsTarget,
	                   int32 RootTranslationsTargetNum,
	                   const float* JointRotationsTarget,
	                   int32 JointRotationsTargetNum,
	                   const float* FullPoseMask,
	                   const float* LeftHandMask,
	                   const float* RightHandMask,
	                   const float* LeftFootMask,
	                   const float* RightFootMask,
	                   const float* RootMask,
	                   int32 MaskNum,
	                   const float* Contacts,
	                   int32 ContactsNum,
	                   const int32* JointParents,
	                   int32 JointParentsNum,
	                   const float* JointRefTranslations,
	                   int32 JointRefTranslationsNum,
	                   const float* JointRefRotations,
	                   int32 JointRefRotationsNum,
	                   int32 LeftHandIdx,
	                   int32 RightHandIdx,
	                   int32 LeftFootIdx,
	                   int32 RightFootIdx,
	                   float ContactThreshold,
	                   float RootMargin,
	                   bool bHasDoubleAnkleJoints);
} // namespace UE::Kimodo::KimodoMotionCorrection
