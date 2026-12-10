// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Math/Transform.h"
#include "Math/Vector.h"

// Local body (w/ oriented scale) to world transform for baked vert data
struct FRelativeBodyTransform
{
	FTransform BoneToBody;
	FVector BodyScale;
	FTransform BodyToGlobal;
};

// Build an FRelativeBodyTransform from a static LocalOffsetTfm and the current bone world transform.
RELATIVEBODYANIMINFO_API void ComputeBodyTransform(
	FRelativeBodyTransform& OutTransform,
	const FTransform& LocalOffsetTfm,
	const FTransform& BoneWorldTfm,
	double SourceScale = 1.0);

// Apply body transform to point (local to world)
RELATIVEBODYANIMINFO_API FVector ApplyBodyTransform(const FRelativeBodyTransform& Transform, const FVector& LocalPos);
// Apply body transform to normal (local to world)
RELATIVEBODYANIMINFO_API FVector ApplyBodyTransformNormal(const FRelativeBodyTransform& Transform, const FVector& LocalNormal);
// Apply inverse body transform to point (world to local)
RELATIVEBODYANIMINFO_API FVector InverseBodyTransform(const FRelativeBodyTransform& Transform, const FVector& WorldPos);
