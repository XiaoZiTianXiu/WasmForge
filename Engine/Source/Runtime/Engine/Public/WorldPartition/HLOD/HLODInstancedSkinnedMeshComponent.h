// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Animation/AnimBank.h"
#include "HLODInstancedSkinnedMeshComponent.generated.h"


UCLASS(HideDropDown, NotPlaceable, MinimalAPI)
class UHLODInstancedSkinnedMeshComponent : public UInstancedSkinnedMeshComponent
{
	GENERATED_UCLASS_BODY()

public:
#if WITH_EDITOR
	ENGINE_API virtual TUniquePtr<FSkinnedMeshComponentDescriptor> AllocateISMComponentDescriptor() const;
#endif
};


// ISM descriptor class based on FSkinnedMeshComponentDescriptor
USTRUCT()
struct FHLODSkinnedMeshComponentDescriptor : public FSkinnedMeshComponentDescriptor
{
	GENERATED_BODY()

#if WITH_EDITOR
	ENGINE_API FHLODSkinnedMeshComponentDescriptor();

	ENGINE_API virtual void InitFrom(const UInstancedSkinnedMeshComponent* Component, bool bInitBodyInstance = true) override;
#endif
};
