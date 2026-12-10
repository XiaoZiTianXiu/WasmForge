// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UAbstractSkeletonLabelBinding;
class UAbstractSkeletonSetBinding;
class USkeleton;
struct FAnimNextGraphLODPose;
struct FUAFBoneTransformLabelBinding;

namespace UE::UAF::AbstractSkeleton
{
	struct FUtils
	{
		// Resolve the binding's bone transform in local space. False if the pose is null, the label binding is null, or the label does not resolve.
		static UAF_API bool GetLocalSpaceTransform(const FUAFBoneTransformLabelBinding& InBinding, const UAbstractSkeletonLabelBinding* InLabelBinding, const FAnimNextGraphLODPose* InPose, FTransform& OutTransform);

		// Resolve the binding's bone transform in component space. False if the pose is null, the label binding is null, or the label does not resolve.
		static UAF_API bool GetComponentSpaceTransform(const FUAFBoneTransformLabelBinding& InBinding, const UAbstractSkeletonLabelBinding* InLabelBinding, const FAnimNextGraphLODPose* InPose, FTransform& OutComponentSpaceTransform);

		// Returns default set + label bindings for the skeleton, lazily creating and caching them per skeleton for callers
		// that have no authored bindings. Safe to call from worker threads.
		static UAF_API void GetOrCreateDefaultBindings(USkeleton* InSkeleton, UAbstractSkeletonSetBinding*& OutSetBinding, UAbstractSkeletonLabelBinding*& OutLabelBinding);
	};
}
