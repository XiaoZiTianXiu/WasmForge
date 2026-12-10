// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprint/BlueprintExtension.h"
#include "SceneStateBlueprintExtension.generated.h"

UCLASS(MinimalAPI)
class USceneStateBlueprintExtension : public UBlueprintExtension
{
	GENERATED_BODY()

	//~ Begin UBlueprintExtension
	virtual void GetAllGraphs(TArray<UEdGraph*>& OutGraphs) const override;
	//~ End UBlueprintExtension
};
