// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "DataAssetToolset.generated.h"

class UDataAsset;
class FJsonObject;
class FJsonValue;

/**
 * Creates and diffs DataAsset assets.
 */
UCLASS(BlueprintType, MinimalAPI)
class UDataAssetToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new DataAsset asset in the project.
	 * @param FolderPath The path to the folder that will contain the asset.
	 * @param AssetName The name of the asset in the folder.
	 * @param AssetType The specific kind of DataAsset to make.
	 * @return The DataAsset that was created.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "DataAssetToolset")
	static UDataAsset* Create(const FString& FolderPath, const FString& AssetName, UClass* AssetType);

	/**
	 * Returns a human-readable text diff between two DataAsset assets.
	 * @param OldAssetPath Content path to the old DataAsset.
	 * @param NewAssetPath Content path to the new DataAsset.
	 * @return Diff text. Empty when the assets are identical.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "DataAssetToolset")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

	//~ Begin UToolsetDefinition Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition Interface

private:
	static TSharedPtr<FJsonValue> Canonicalize(UDataAsset* Asset);

	friend class FDataAssetToolsetSpec;
};
