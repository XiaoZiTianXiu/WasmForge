// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "NiagaraToolsetsCommon.h"
#include "NiagaraToolset_Assets.h"

#include "NiagaraToolsetsSettings.generated.h"

UCLASS(config = NiagaraToolsets, defaultconfig, meta=(DisplayName="Niagara Toolsets"), MinimalAPI)
class UNiagaraToolsetsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:

	// Begin UDeveloperSettings Interface
	virtual FName GetCategoryName() const override;
	virtual FName GetSectionName() const override;
	virtual FText GetSectionText() const override;
	// END UDeveloperSettings Interface

	/** Information given to the AI about where it should look for assets when working with Niagara. */
	UPROPERTY(config, EditAnywhere, Category="Niagara Toolsets")
	TArray<FNiagaraToolsetAssetDiscoveryGroup> AssetDiscoveryGroups;
};
