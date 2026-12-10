// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LODPose.h"

#define UE_API UAF_API

struct FBlendedHeapCurve;
namespace UE
{
	namespace Anim
	{
		struct FHeapAttributeContainer;
		struct FMeshAttributeContainer;
	}

	namespace UAF
	{
		class FPoseValueBundle;
	}
}

namespace UE::UAF
{
	// Copies all unbound data and remaps floats, transforms, integers, vectors and quaternions.
	// Output must be initialized. Bound input wins. Bound bones are not changed.
	UE_API void CopyNonBoneValues(const FPoseValueBundle& Input, FPoseValueBundle& Output);

	// Converts bones between the FLODPose and the FPoseValueBundle representations
	UE_API void ConvertBones(const FLODPoseHeap& Input, FPoseValueBundle& Output);
	UE_API void ConvertBones(const FLODPoseStack& Input, FPoseValueBundle& Output);
	UE_API void ConvertBones(const FPoseValueBundle& Input, FLODPoseHeap& Output);
	UE_API void ConvertBones(const FPoseValueBundle& Input, FLODPoseStack& Output);

	// Converts bones between the FBlendedCurve and the FPoseValueBundle representations
	UE_API void ConvertCurves(const FBlendedHeapCurve& Input, FPoseValueBundle& Output);
	UE_API void ConvertCurves(const FBlendedCurve& Input, FPoseValueBundle& Output);
	UE_API void ConvertCurves(const FPoseValueBundle& Input, FBlendedHeapCurve& Output);
	UE_API void ConvertCurves(const FPoseValueBundle& Input, FBlendedCurve& Output);

	// Converts bones between the AttributeContainer and the FPoseValueBundle representations
	UE_API void ConvertAttributes(const Anim::FStackAttributeContainer& Input, FPoseValueBundle& Output);
	UE_API void ConvertAttributes(const Anim::FHeapAttributeContainer& Input, FPoseValueBundle& Output);
	UE_API void ConvertAttributes(const Anim::FMeshAttributeContainer& Input, FPoseValueBundle& Output);
	UE_API void ConvertAttributes(const FPoseValueBundle& Input, Anim::FStackAttributeContainer& Output);
	UE_API void ConvertAttributes(const FPoseValueBundle& Input, Anim::FHeapAttributeContainer& Output);
	UE_API void ConvertAttributes(const FPoseValueBundle& Input, Anim::FMeshAttributeContainer& Output);
}

#undef UE_API
