// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Graph/AnimNext_LODPose.h"
#include "AnimNextSkeletalMeshComponentLibrary.generated.h"

class USkeletalMeshComponent;

// Access to non-UProperty/UFunction data on USkeletalMeshComponent
UCLASS()
class UAnimNextSkeletalMeshComponentLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Returns the reference pose for the specified component
	UFUNCTION(BlueprintCallable, BlueprintInternalUseOnly)
	static FAnimNextGraphReferencePose GetReferencePose(USkeletalMeshComponent* InComponent);
};
