// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"

#include "UnrealAssetInfo.generated.h"

/**
 * Says which Unreal asset a manifest is about.
 *
 * A manifest otherwise carries nothing that identifies the asset it belongs to: dc:title is display text and names
 * nothing, and the hash binding proves only that the manifest matches the bytes it is stored in, not what those bytes
 * are called. Recording the path is what lets a reader holding a manifest say which asset produced it.
 *
 * It is a statement we make about ourselves that nothing cross-checks - a path recorded here and a package the manifest
 * actually sits in can disagree, and only the signature says who claimed otherwise.
 *
 * Expected to grow, source control revision being the obvious next thing, which is why it is a struct rather than a
 * bare path.
 *
 * Reflected, and so at global scope with the plugin's name on it, because UHT has no support for a reflected type inside
 * a namespace. Use the alias below, not this name - except in a UPROPERTY, which UHT resolves before the alias exists.
 */
USTRUCT()
struct FAssetProvenance_UnrealAssetInfo
{
	GENERATED_BODY()

	/** The asset the manifest describes, as it was named when the manifest recorded it. */
	UPROPERTY()
	FSoftObjectPath AssetPath;

	friend bool operator==(const FAssetProvenance_UnrealAssetInfo& InLeft, const FAssetProvenance_UnrealAssetInfo& InRight)
	{
		return InLeft.AssetPath == InRight.AssetPath;
	}
};

namespace UE::AssetProvenance
{
using FUnrealAssetInfo = FAssetProvenance_UnrealAssetInfo;
}
