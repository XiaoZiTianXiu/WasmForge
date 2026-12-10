// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Components/SceneComponent.h"

#include "SkeletalMeshComponentInstanceData.generated.h"

class USkeletalMeshComponent;

/** Saves internal SkeletalMesh (transient) state that gets lost at reconstruction for Blueprint created components. */
USTRUCT()
struct FSkeletalMeshComponentInstanceData : public FSceneComponentInstanceData
{
	GENERATED_BODY()
	
	FSkeletalMeshComponentInstanceData() = default;
	explicit FSkeletalMeshComponentInstanceData(const USkeletalMeshComponent* SourceComponent);
	
	virtual bool ContainsData() const override;
	virtual void ApplyToComponent(UActorComponent* Component, const ECacheApplyPhase CacheApplyPhase) override;

	uint8 bUpdateAnimationInEditor : 1;
	uint8 bUpdateClothInEditor : 1;
};
