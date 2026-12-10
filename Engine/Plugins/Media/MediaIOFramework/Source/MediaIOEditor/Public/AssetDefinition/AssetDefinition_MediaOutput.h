// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "AssetDefinitionDefault.h"
#include "AssetDefinition_MediaOutput.generated.h"

#define UE_API MEDIAIOEDITOR_API

UCLASS(MinimalAPI, Abstract)
class UAssetDefinition_MediaOutput : public UAssetDefinitionDefault
{
	GENERATED_BODY()
public:
	// UAssetDefinition Begin
	UE_API virtual FLinearColor GetAssetColor() const override;
	UE_API virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	UE_API virtual bool CanImport() const override;
	// UAssetDefinition End
};

#undef UE_API
