// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AssetDefinitionDefault.h"

#include "AssetDefinitionDefault_AudioDiffable.generated.h"

UCLASS(Abstract, MinimalAPI)
class UAssetDefinitionDefault_AudioDiffable : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	//~ Begin UAssetDefinition interface
	AUDIOEDITOR_API virtual EAssetCommandResult PerformAssetDiff(const FAssetDiffArgs& DiffArgs) const override;
	//~ End UAssetDefinition interface

};
