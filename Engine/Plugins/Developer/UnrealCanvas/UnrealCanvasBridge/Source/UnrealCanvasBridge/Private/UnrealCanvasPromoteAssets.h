// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "UnrealCanvasMCPToolMacro.h"
#include "UnrealCanvasToolList.h"
#include "Templates/Tuple.h"

class FJsonObject;
class UObject;

/**
 * MCP tool: copies assets out of roots that do not last (the conversion cache, /Temp) into a content folder, with
 * every package they use from those roots, and points the copies at each other. A given asset outside the roots stays
 * where it is, and its references into them move to the copies. Content under /Game is never copied.
 * Tool name: PromoteAssets
 */
DECLARE_UNREALCANVAS_MCP_TOOL_ASYNC(FUnrealCanvasPromoteAssetsTool, "PromoteAssets");

namespace UE::UnrealCanvasBridge
{
	void AddPromoteAssetsTools(FUnrealCanvasToolList& OutTools);
}

namespace UE::UnrealCanvasBridge::PromoteAssets
{
	/** More packages than this to copy is refused: a promotion that large is a mistake in what was asked. */
	constexpr int32 MaxPackages = 1000;

	/** A PromoteAssets call, read from its arguments. */
	struct FRequest
	{
		/** The given assets, as package names. */
		TArray<FString> Packages;

		/** The content folder the copies go under, without a trailing slash. */
		FString Folder;

		/** The roots copied from, each as "/Root/". */
		TArray<FString> FromRoots;

		/** Save a retargeted asset that has unsaved changes, rather than refuse. */
		bool bSaveReferencers = false;
	};

	/** Something a promotion can't do as asked, by asset or package. */
	struct FRefusal
	{
		FString Name;
		FString Reason;
	};

	/** What a promotion would do, found before anything changes. */
	struct FPlan
	{
		/** Each package to copy and the package it becomes, in the order they were found. */
		TArray<TPair<FString, FString>> Copies;

		/** Given assets outside the roots that use a package being copied: their references move to the copies. */
		TArray<UObject*> Retargets;

		/** Content packages used from outside the roots, which stay where they are. */
		TArray<FString> Kept;

		/** Destinations something already holds. */
		TArray<FString> Taken;

		/** Why the promotion can't go ahead as asked. */
		TArray<FRefusal> Refused;
	};

	/** The roots copied from when a call names none: the conversion cache and /Temp. */
	TArray<FString> DefaultFromRoots();

	/** Root as "/Root/", or empty when it is no content root. Whether it is mounted yet is not asked. */
	FString NormalizeRoot(const FString& Root);

	/** The root in FromRoots that PackageName is under, or empty. */
	FString RootOf(const FString& PackageName, TConstArrayView<FString> FromRoots);

	/** The package PackageName becomes under Folder: its path below Root. */
	FString DestinationFor(const FString& PackageName, const FString& Root, const FString& Folder);

	/** Reads a call's arguments. False, with the reason, when one is missing or malformed. */
	bool ParseRequest(const FJsonObject& Params, FRequest& OutRequest, FString& OutError);

	/**
	 * Finds what Request would copy, retarget and keep, loading the given assets and what they use from the roots.
	 * Uses come from the asset registry and from the loaded objects, so an unsaved package counts. False, with the
	 * reason, when a given asset is missing or the copy would pass MaxPackages.
	 */
	bool MakePlan(const FRequest& Request, FPlan& OutPlan, FString& OutError);
}
