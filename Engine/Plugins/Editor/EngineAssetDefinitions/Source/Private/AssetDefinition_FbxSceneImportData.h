// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/FbxSceneImportData.h"
#include "AssetDefinitionDefault.h"

#include "AssetDefinition_FbxSceneImportData.generated.h"

UCLASS()
class UAssetDefinition_FbxSceneImportData : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FText GetAssetDisplayName() const override { return NSLOCTEXT("AssetTypeActions", "AssetTypeActions_SceneImportData", "Fbx Scene Import Data"); }
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(FColor(255,0,255)); }
	virtual TSoftClassPtr<UObject> GetAssetClass() const override { return UFbxSceneImportData::StaticClass(); }
	virtual bool CanImport() const override { return true; }
	// UAssetDefinition End
};
