// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"

class UClass;
struct FAssetData;

/**
 * Asset permission checks shared by the RigMapper scripting tools, so that a script or an AI client can do no more with
 * assets than the user could through the editor UI: see, edit, create or reference them. They apply what a project such
 * as UEFN sets on IAssetTools: the object path delegates, the class permission lists and the folder permission lists.
 *
 * Two kinds of package have no content browser folder, so the folder permission lists have nothing to match them against:
 * an object in the transient package passes every check, and a /Temp package skips only the folder lists.
 *
 * Python calls the tools directly rather than through the toolset dispatch, so each tool checks for itself.
 */
namespace UE::RigMapper::AssetAccess
{
	/** Whether the user can see InAsset. */
	bool CanReadAsset(const UObject& InAsset, FString& OutError);

	/** Whether the user can see and edit InAsset. */
	bool CanEditAsset(const UObject& InAsset, FString& OutError);

	/**
	 * Whether the user can create an asset of InClass at InObjectPath ("/Package/Path/Name.Name"), and then see and
	 * edit what was created.
	 */
	bool CanCreateAsset(const FString& InObjectPath, const UClass& InClass, FString& OutError);

	/**
	 * Whether InReferencingAsset may reference the asset at InReferencedPath: the user can see it, and the editor's asset
	 * reference filter allows it. A redirector is followed, and what it leads to is checked as well. A null path passes.
	 */
	bool CanReferenceAsset(const UObject* InReferencingAsset, const FSoftObjectPath& InReferencedPath, FString& OutError);

	/** Whether the user can see InAsset, an asset registry entry, without loading it. */
	bool IsAssetVisible(const FAssetData& InAsset);

	/**
	 * Loads the asset a script gave the path of, if the user can see it. An asset the user cannot see is reported
	 * exactly as a missing one is, so that the result does not reveal that it exists, and is not loaded to find out.
	 * An asset already in memory is checked the same way.
	 */
	UObject* LoadVisibleAsset(const FSoftObjectPath& InPath, ELoadFlags InLoadFlags = LOAD_None);

	template<typename ObjectType>
	ObjectType* LoadVisibleAsset(const FSoftObjectPath& InPath, ELoadFlags InLoadFlags = LOAD_None)
	{
		return Cast<ObjectType>(LoadVisibleAsset(InPath, InLoadFlags));
	}
}
