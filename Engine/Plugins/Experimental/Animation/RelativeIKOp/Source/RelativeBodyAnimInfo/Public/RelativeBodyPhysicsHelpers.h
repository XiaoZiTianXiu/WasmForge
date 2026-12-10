// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"

class UPhysicsAsset;
struct FKShapeElem;

struct FRelativeBodyPhysHelpers
{
	// Shape element on the physics asset body for the named bone.
	// Returns nullptr if no body matches the bone (or the body has no element at ShapeIdx).
	RELATIVEBODYANIMINFO_API static const FKShapeElem* FindBodyShape(
		const UPhysicsAsset* PhysAsset,
		FName BoneName,
		int32 ShapeIdx = 0);

	// Reference shape scale factor
	RELATIVEBODYANIMINFO_API static FVector CalcReferenceShapeScale3D(const FKShapeElem* ShapeElem);

	// Convenience accessors. All take (PhysAsset, BoneName) and default ShapeIdx = 0.
	// Each returns Identity / zero / one when the shape lookup fails.
	RELATIVEBODYANIMINFO_API static FTransform GetBodyTransform(
		const UPhysicsAsset* PhysAsset,
		FName BoneName,
		int32 ShapeIdx = 0);
	
	RELATIVEBODYANIMINFO_API static FQuat GetBodyRotation(
		const UPhysicsAsset* PhysAsset,
		FName BoneName,
		int32 ShapeIdx = 0);
	
	RELATIVEBODYANIMINFO_API static FVector GetBodyTranslation(
		const UPhysicsAsset* PhysAsset,
		FName BoneName,
		int32 ShapeIdx = 0);
	
	RELATIVEBODYANIMINFO_API static FVector GetBodyOrientedScale(
		const UPhysicsAsset* PhysAsset,
		FName BoneName,
		int32 ShapeIdx = 0);
};
