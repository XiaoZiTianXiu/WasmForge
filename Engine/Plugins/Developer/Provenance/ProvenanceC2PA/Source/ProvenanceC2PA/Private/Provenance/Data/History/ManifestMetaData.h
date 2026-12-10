// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "Provenance/Payload/UnrealProvenanceFormatVersionC2PA.h"
#include "UObject/ObjectMacros.h"

#include "ManifestMetaData.generated.h"

/**
 * Which asset a manifest is about, what it looks like, and which build recorded it.
 *
 * State rather than history: only the latest value of any field here reaches a manifest, and recording one again
 * replaces what was there instead of adding to it. That is what separates this from FProvenanceC2PA_ManifestHistory's
 * other fields, which accumulate.
 *
 * **Whether a signature spends a field is decided per field, and decided in one place.** Some of this carries into the
 * successor and some is spent by the signature that used it, and which is which is not a property of being metadata -
 * @see CopyRetainedSuccessorInfo, which is the only thing that answers it. Today identity carries and the thumbnail
 * does not, on the grounds that a manifest restating the same image every version is what makes a chain expensive.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_ManifestMetaData
{
	GENERATED_BODY()

	/**
	 * Which asset this is about, as last reconciled. Restated in every manifest built from this.
	 *
	 * Spelled at global scope rather than through the UE::AssetProvenance alias, which UHT does not resolve.
	 */
	UPROPERTY()
	FAssetProvenance_UnrealAssetInfo AssetInfo;

	/**
	 * Whether anything has ever been recorded about which asset this is.
	 *
	 * Distinct from the path above being empty, and the two must not be confused. A path is a statement about identity
	 * that nothing cross-checks, so a caller may state one naming no asset at all - and a manifest then says the asset has
	 * gone there, which is a different claim from saying nothing about it.
	 */
	UPROPERTY()
	bool bHasAssetInfo = false;

	/**
	 * The claim thumbnail's encoded bytes, and empty where none was recorded.
	 *
	 * Spent by the signature that carries it: a successor starts without one, so a version that should show what the
	 * asset looks like has to be told again.
	 */
	UPROPERTY()
	TArray<uint8> Thumbnail;

	/** What Thumbnail holds, and empty alongside an empty thumbnail. */
	UPROPERTY()
	FString ThumbnailMimeType;

	/**
	 * Which build last recorded an action here, and unset until one has.
	 *
	 * Stamped by every append, so it always names whoever wrote the newest entry. That is what an engine upgrade is
	 * compared against when the asset is next loaded. @see EngineIdentityUpdate::ReconcileWithRunningEngine.
	 */
	UPROPERTY()
	FProvenanceC2PA_EngineIdentity Engine;

	/** Which shape the build above wrote its reflected data in. */
	UPROPERTY()
	EUnrealProvenanceFormatVersionC2PA FormatVersion = CurrentUnrealProvenanceFormatVersionC2PA;
};

namespace UE::ProvenanceC2PA
{
using FManifestMetaData = FProvenanceC2PA_ManifestMetaData;
}
