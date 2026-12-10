// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "UObject/Object.h"
#include "LoreBranchExplorerUserSettings.generated.h"

UCLASS(config=EditorPerProjectUserSettings)
class ULoreBranchExplorerUserSettings : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(config)
	bool bShowAllPersonalBranches = false;

	// Only IDs are persisted; display names are rebuilt from branch data after BranchListChanged
	UPROPERTY(config)
	TArray<FString> ShownPersonalBranchOwnerIds;

	// Only IDs are persisted; must be restored after branch list is available
	UPROPERTY(config)
	TArray<FString> ExpandedBranchIds;

	void LoadSettings(const FString& InProjectId);
	void SaveSettings(const FString& InProjectId);

private:
	FString GetConfigFilePath(const FString& InProjectId) const;
};
