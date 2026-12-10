// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"

#include "UAFBlendMaskEditorLibrary.generated.h"

#define UE_API UAFEDITOR_API

class USkeleton;
class UUAFSkeletonBlendMask;

/**
 * Editor scripting (Python / Editor Utility Blueprint) support for UAF blend masks.
 *
 * A skeleton blend mask holds a weight per bone, and a bone without its own weight inherits the weight of its closest weighted ancestor.
 * The Blend Mask editor shows a bone with its own weight as overridden.
 * The root bone always has its own weight, and a new mask sets the root weight to 1.
 * To layer one limb, set the root weight to 0 and the weight of the limb's top bone to 1.
 *
 * Every successful edit is one undoable transaction, and updates the mask's runtime weights without a save.
 * A Blend Layer that is already running keeps the weights it read until it restarts.
 * A failed call logs a warning and changes nothing.
 */
UCLASS(MinimalAPI)
class UUAFBlendMaskEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Creates a skeleton blend mask asset.
	 * The new mask matches a Blend Mask created in the editor with UAFSkeletonBlendMask and the same skeleton picked.
	 * @param PackagePath	Folder for the new asset, eg "/Game/Animation".
	 * @param AssetName		Name of the new asset.
	 * @param Skeleton		Skeleton whose bones the mask weights.
	 * Returns the new mask, or null on failure, eg if the asset already exists.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Blend Mask|Editing")
	static UE_API UUAFSkeletonBlendMask* CreateSkeletonBlendMask(const FString& PackagePath, const FString& AssetName, USkeleton* Skeleton);

	/**
	 * Sets a bone's own weight, in [0, 1].
	 * Descendants without their own weight inherit this weight.
	 * Returns false and changes nothing if the bone isn't in the mask or the weight is outside [0, 1].
	 * Weights are not clamped.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Blend Mask|Editing", meta = (ScriptMethod))
	static UE_API bool SetBoneWeight(UUAFSkeletonBlendMask* BlendMask, FName BoneName, float Weight);

	/**
	 * Clears a bone's own weight, so the bone inherits the weight of its closest weighted ancestor.
	 * Returns false if the bone isn't in the mask or is the root bone.
	 * The root bone always keeps its own weight.
	 * Clearing a bone that already inherits its weight succeeds and changes nothing.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Blend Mask|Editing", meta = (ScriptMethod))
	static UE_API bool ClearBoneWeight(UUAFSkeletonBlendMask* BlendMask, FName BoneName);

	/**
	 * Gets the weight a bone blends with, whether the bone's own weight or an inherited one.
	 * Returns false if the bone isn't in the mask.
	 */
	UFUNCTION(BlueprintCallable, Category = "UAF|Blend Mask|Editing", meta = (ScriptMethod))
	static UE_API bool GetBoneWeight(const UUAFSkeletonBlendMask* BlendMask, FName BoneName, float& OutWeight);

	/** Returns true if the bone has its own weight rather than an inherited one. */
	UFUNCTION(BlueprintCallable, Category = "UAF|Blend Mask|Editing", meta = (ScriptMethod))
	static UE_API bool HasOwnBoneWeight(const UUAFSkeletonBlendMask* BlendMask, FName BoneName);

private:
	// Returns the table index of the bone's entry in the mask.
	// Logs a warning and returns INDEX_NONE if the mask, its table, its skeleton or the bone is missing.
	static int32 FindBoneIndex(const UUAFSkeletonBlendMask* BlendMask, FName BoneName, const TCHAR* Function);
};

#undef UE_API
