// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetDefinition_PCGGraphInterface.h"

#include "AssetDefinition_PCGGraphInstance.generated.h"

UCLASS()
class UAssetDefinition_PCGGraphInstance : public UAssetDefinition_PCGGraphInterface
{
	GENERATED_BODY()

public:
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	EAssetCommandResult PerformAssetDiff(const FAssetDiffArgs& DiffArgs) const override;
};
