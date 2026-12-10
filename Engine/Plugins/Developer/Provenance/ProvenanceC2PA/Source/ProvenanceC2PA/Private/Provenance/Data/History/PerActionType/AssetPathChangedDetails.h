// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"

#include "AssetPathChangedDetails.generated.h"

/**
 * Where the asset moved to, recorded as an action of Unreal's own because the standard has no notion of one.
 *
 * Recorded rather than inferred from the asset information the history also carries: replacing that information is what
 * destroys the evidence that it ever said anything else, so the transition has to be written down as it happens.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_AssetPathChangedDetails
{
	GENERATED_BODY()

	/** Where the asset is now, not where it was. */
	UPROPERTY()
	FSoftObjectPath NewAssetPath;
};

namespace UE::ProvenanceC2PA
{
using FAssetPathChangedDetails = FProvenanceC2PA_AssetPathChangedDetails;
}
