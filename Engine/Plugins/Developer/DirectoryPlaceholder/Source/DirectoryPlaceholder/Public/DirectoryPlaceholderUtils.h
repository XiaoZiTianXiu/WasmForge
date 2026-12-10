// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "DirectoryPlaceholderUtils.generated.h"

/**
 * Library functions for operations on directory placeholder assets
 */
UCLASS()
class DIRECTORYPLACEHOLDER_API UDirectoryPlaceholderLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Delete all unnecessary placeholder assets in this folder (and sub-folders) */
	UFUNCTION(BlueprintCallable, Category = "DirectoryPlaceholder")
	static void CleanupPlaceholdersInPath(const FString& Path);

	/** Delete all unnecessary placeholder assets in these folders (and sub-folders) */
	UFUNCTION(BlueprintCallable, Category = "DirectoryPlaceholder")
	static void CleanupPlaceholdersInPaths(const TArray<FString>& Paths);
	
	/** Delete all placeholder assets in this folder (and sub-folders) */
	UFUNCTION(BlueprintCallable, Category = "DirectoryPlaceholder")
	static void DeletePlaceholdersInPath(const FString& Path);
};
