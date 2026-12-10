// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/PoseableMeshComponent.h"
#include "PoseSearchMeshComponent.generated.h"

UCLASS()
class UPoseSearchMeshComponent : public UPoseableMeshComponent
{
	GENERATED_BODY()
public:

	void Refresh();
	void Initialize(const FTransform& InComponentToWorld);
};
