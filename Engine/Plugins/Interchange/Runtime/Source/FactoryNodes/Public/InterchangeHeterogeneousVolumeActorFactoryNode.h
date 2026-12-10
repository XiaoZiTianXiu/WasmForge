// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "InterchangeActorFactoryNode.h"

#include "InterchangeHeterogeneousVolumeActorFactoryNode.generated.h"

#define UE_API INTERCHANGEFACTORYNODES_API

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeHeterogeneousVolumeActorFactoryNode : public UInterchangeActorFactoryNode
{
	GENERATED_BODY()

public:
	UE_API UClass* GetObjectClass() const override;

	/** Gets the Uid of the material that should be assigned to the spawned HeterogeneousVolumeActor at its single material slot */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | HeterogeneousVolumeActor")
	UE_API bool GetCustomVolumetricMaterialUid(FString& MaterialFactoryNodeUid) const;

	/** Sets the Uid of the material that should be assigned to the spawned HeterogeneousVolumeActor at its single material slot */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | HeterogeneousVolumeActor")
	UE_API bool SetCustomVolumetricMaterialUid(const FString& MaterialFactoryNodeUid);

private:
	IMPLEMENT_NODE_ATTRIBUTE_KEY(MaterialDependency)
};

#undef UE_API
