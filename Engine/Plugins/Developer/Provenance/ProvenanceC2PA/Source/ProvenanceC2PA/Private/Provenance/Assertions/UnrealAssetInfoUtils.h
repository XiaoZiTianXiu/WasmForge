// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Assertions/UnrealAssetProvenanceInfoC2PA.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/**
 * Turns what we know about an asset into what a manifest carries, and back.
 *
 * Both directions live together because they have to agree about a format that outlives either of them: what is
 * written today is read by builds that do not exist yet, and what is read today was written by builds that are gone.
 */
namespace UE::ProvenanceC2PA::UnrealAssetInfoUtils
{
/**
 * @return What the manifest should be titled, or an empty string if InAssetInfo names no asset.
 *
 * The asset's package short name plus the extension its file carries, so /Game/Art/Leaf.Leaf reads as Leaf.uasset.
 * dc:title is display text and identifies nothing, so this is a courtesy to whoever opens the manifest in a viewer
 * rather than a statement anything relies on - the assertion is what actually names the asset.
 *
 * Built from the package name rather than the object name, because that is what the file on disk is called: an asset
 * at /Game/Art/Leaf.Something lives in Leaf.uasset, not Something.uasset.
 */
FString MakeTitle(const AssetProvenance::FUnrealAssetInfo& InAssetInfo);

/**
 * @return InAssetInfo as the data an assertion carries.
 * @see ManifestFromHistory, which puts it in the definition it builds.
 */
TSharedRef<FJsonObject> MakeAssertionData(const AssetProvenance::FUnrealAssetInfo& InAssetInfo);

/**
 * Reads back the asset information recorded into InManifest.
 *
 * @return What the manifest says, or unset if it records none or the record could not be read. Which build wrote it,
 * and in which format, is the com.epicgames.unreal.engine assertion's to say.
 */
TOptional<FUnrealAssetProvenanceInfoC2PA> ReadFromManifest(const FJsonObject& InManifest);
}
