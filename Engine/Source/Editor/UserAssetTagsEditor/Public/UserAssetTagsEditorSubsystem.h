// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "UserAssetTagsEditorSubsystem.generated.h"

#define UE_API USERASSETTAGSEDITOR_API

/**
 *  Scripting / reflection entry point for the User Asset Tags API. Mirrors the
 *  UE::UserAssetTags namespace functions so the operations are reachable from
 *  Blueprint and Python (via unreal.get_editor_subsystem). For C++ callers,
 *  prefer the namespace API in UserAssetTagEditorUtilities.h.
 *
 *  Writes require a loaded UObject*. Tag names are without the "UAT." prefix
 *  on the API surface; the prefix is applied internally by the underlying
 *  helpers.
 */
UCLASS(MinimalAPI, DisplayName = "User Asset Tags Editor Subsystem")
class UUserAssetTagsEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Returns the User Asset Tags currently set on a loaded asset, without the UAT. prefix. */
	UFUNCTION(BlueprintCallable, Category = "User Asset Tags")
	UE_API TArray<FName> GetUserAssetTags(const UObject* Asset) const;

	/** Returns true if the loaded asset has the given User Asset Tag. */
	UFUNCTION(BlueprintCallable, Category = "User Asset Tags")
	UE_API bool HasUserAssetTag(const UObject* Asset, FName Tag) const;

	/** Adds a User Asset Tag to a loaded asset, if it didn't have it already. */
	UFUNCTION(BlueprintCallable, Category = "User Asset Tags")
	UE_API void AddUserAssetTag(UObject* Asset, FName Tag);

	/** Removes a User Asset Tag from a loaded asset. Returns true when the tag was present and removed. */
	UFUNCTION(BlueprintCallable, Category = "User Asset Tags")
	UE_API bool RemoveUserAssetTag(UObject* Asset, FName Tag);
};

#undef UE_API
