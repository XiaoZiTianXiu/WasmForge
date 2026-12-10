// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "BoneMapping.generated.h"

USTRUCT(BlueprintType)
struct FAnimNextBoneMapping
{
	GENERATED_BODY()

	/** Bone to map from  */
	UPROPERTY(EditAnywhere, Category = "Default")
	FName SourceBone;

	/** Bone to map to */
	UPROPERTY(EditAnywhere, Category = "Default")
	FName TargetBone;
};