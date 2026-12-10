// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/NotNull.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/ValueRuntime/ValueSpace.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	class FNamedSetSchema;

	// The spaces one evaluation blends in.
	struct FUAFRotationBlendSpaces
	{
		EMixedSpaceFlags BlendRotationSpace = EMixedSpaceFlags::None;

		EMixedSpaceFlags RotationSpaceA = EMixedSpaceFlags::None;
		EMixedSpaceFlags RotationSpaceB = EMixedSpaceFlags::None;

		bool bSpacesCompatible = false;
	};

	// Helpers for preparing the inputs of a two-pose blend.
	struct FUAFBlendTwoUtils
	{
		// Returns the spaces to blend in for the option and the inputs. Additives, and poses that cannot convert, keep their own space.
		[[nodiscard]] UE_API static FUAFRotationBlendSpaces ResolveSpaces(EUAFBlendRotationSpace RotationSpace, const FPoseValueBundle& InputA, const FPoseValueBundle& InputB, TNotNull<const TCHAR*> OpName);

		// Fills an empty input for a blend with an input in OtherSpace.
		UE_API static void InitEmptyInput(FPoseValueBundle& EmptyInput, const FValueSpace& OtherSpace);

		// Converts the inputs and returns the one to blend into. Read the inputs only after this call.
		[[nodiscard]] UE_API static FPoseValueBundleCoWRef& PrepareBlend(const FUAFRotationBlendSpaces& Spaces, FPoseValueBundleCoWRef& InputRefA, FPoseValueBundleCoWRef& InputRefB);

		UE_API static void ConvertOutputBack(const FUAFRotationBlendSpaces& Spaces, FPoseValueBundle& Output);

		[[nodiscard]] static bool IsLocalOrMixed(const FValueSpace& Space);
		[[nodiscard]] static bool CanConvertSpace(const FValueSpace& Space);

		// Whether every bone in the set has its parent, which converting bone space needs.
		[[nodiscard]] static bool CanConvertBoneSpace(const FNamedSetSchema& NamedSet);

		// Returns the space's rotation flags, None for local rotations.
		[[nodiscard]] static EMixedSpaceFlags GetRotationFlags(const FValueSpace& Space);

		// Whether the spaces match in everything but rotation. Local counts as mixed with no flags.
		[[nodiscard]] static bool HaveSameSpaceApartFromRotation(const FValueSpace& SpaceA, const FValueSpace& SpaceB);

		// Converts the pose's rotations to TargetRotationSpace.
		static void ConvertRotationSpace(FPoseValueBundle& Pose, EMixedSpaceFlags TargetRotationSpace);
	};
}

#undef UE_API
