// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsAssetGenerationSettings.generated.h"

UCLASS(MinimalAPI, config=EditorPerProjectUserSettings)
class UPhysicsAssetGenerationSettings : public UObject
{
	GENERATED_BODY()

public:
	UPhysicsAssetGenerationSettings()
	{
	}

	UPROPERTY(EditAnywhere, Category="Body Creation", meta=(ShowOnlyInnerProperties))
	FPhysAssetCreateParams CreateParams;
};