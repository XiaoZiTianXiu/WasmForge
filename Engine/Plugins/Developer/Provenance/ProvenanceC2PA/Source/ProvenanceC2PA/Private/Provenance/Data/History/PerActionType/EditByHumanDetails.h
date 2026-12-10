// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "UObject/ObjectMacros.h"

#include "EditByHumanDetails.generated.h"

/**
 * What a person editing the asset recorded beyond the common action data.
 *
 * Names no ingredients, deliberately: an edit that consumed another asset is a placement as well as an edit, and the
 * placement is what names what it took.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_EditByHumanDetails
{
	GENERATED_BODY()

	/** How the work was done, which is what separates hand tools from an algorithm a person ran. */
	UPROPERTY()
	EAssetProvenance_HumanEditType EditType = EAssetProvenance_HumanEditType::ManualTools;
};

namespace UE::ProvenanceC2PA
{
using FEditByHumanDetails = FProvenanceC2PA_EditByHumanDetails;
}
