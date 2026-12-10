// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "UObject/ObjectMacros.h"

#include "CreationByHumanDetails.generated.h"

/**
 * What a person creating the asset in Unreal recorded beyond the common action data.
 *
 * Names no ingredients: what a manifest says created the asset can only be written once, and a creation by a person
 * consumed nothing the specification lets it name.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_CreationByHumanDetails
{
	GENERATED_BODY()

	/** The specification requires this action in particular to state how the content came to be. */
	UPROPERTY()
	EAssetProvenance_CreationSourceType SourceType = EAssetProvenance_CreationSourceType::Human;
};

namespace UE::ProvenanceC2PA
{
using FCreationByHumanDetails = FProvenanceC2PA_CreationByHumanDetails;
}
