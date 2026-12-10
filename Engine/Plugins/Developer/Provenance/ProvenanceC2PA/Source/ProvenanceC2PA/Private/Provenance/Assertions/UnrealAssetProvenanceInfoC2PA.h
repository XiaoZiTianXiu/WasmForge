// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "UObject/ObjectMacros.h"

#include "UnrealAssetProvenanceInfoC2PA.generated.h"

/**
 * What goes into the com.epicgames.unreal.asset assertion: which asset the manifest is about.
 *
 * Exported as struct text rather than serialized, so that it is legible in any C2PA viewer and so that a payload
 * written by a different build still reads: an unknown property is skipped and a missing one keeps its default here,
 * which is what lets fields be added without breaking older readers. Which build wrote it, and which format the text is
 * in, are stated once per manifest by the com.epicgames.unreal.engine assertion.
 */
USTRUCT()
struct FUnrealAssetProvenanceInfoC2PA
{
	GENERATED_BODY()

	// Spelled at global scope rather than through the UE::AssetProvenance alias, which UHT does not resolve.
	UPROPERTY()
	FAssetProvenance_UnrealAssetInfo AssetInfo;
};
