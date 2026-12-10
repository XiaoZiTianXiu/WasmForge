// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "UObject/NameTypes.h"

class UAnimSequence;
class USkeletalMesh;
struct FAnimGenOfflineFootContactDebugData;

namespace UE::AnimGenOffline
{
	// Samples paired bone positions in the finished animation. Missing mappings clear stored directions.
	void CaptureFootContactDirections(
		const USkeletalMesh& Mesh,
		const UAnimSequence& Animation,
		TConstArrayView<FName> ContactBoneNames,
		TConstArrayView<FTransform> Trajectory,
		FAnimGenOfflineFootContactDebugData& ContactData);

	// Aligns the stock footprint's local +X axis to the projected rear to front direction.
	bool TryGetFootContactRotation(const FVector& WorldForward, FRotator& OutRotation);
}
