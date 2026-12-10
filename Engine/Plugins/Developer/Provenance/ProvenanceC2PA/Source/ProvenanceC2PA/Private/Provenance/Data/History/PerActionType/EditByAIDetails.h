// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "UObject/ObjectMacros.h"

#include "EditByAIDetails.generated.h"

/**
 * What a model editing the asset recorded beyond the common action data.
 *
 * A generative pass over content that already exists cannot say it *created* anything: a manifest holds at most one
 * created-or-opened action, and an asset that was opened has already spent it. So a later generative pass is an edit
 * naming its own inputs, which is the same shape as the creation and a different action.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_EditByAIDetails
{
	GENERATED_BODY()

	/** How the model changed what was there, which the specification has its own vocabulary for. */
	UPROPERTY()
	EAssetProvenance_GenerativeEditType EditType = EAssetProvenance_GenerativeEditType::AlteredExistingContent;

	/** @see FCreationByAIDetails::PromptText - empty means nothing was disclosed. */
	UPROPERTY()
	FString PromptText;

	/** @see FCreationByAIDetails::bPromptIsSensitive */
	UPROPERTY()
	bool bPromptIsSensitive = false;

	/** Indexes FManifestHistory::Disclosures, or INDEX_NONE where nothing was disclosed about the model. */
	UPROPERTY()
	int32 DisclosureIndex = INDEX_NONE;

	/** IDs of the ingredients fed to the model. Excludes the prompt, which is synthesized when the manifest is built. */
	UPROPERTY()
	TArray<FString> InputIngredientIds;
};

namespace UE::ProvenanceC2PA
{
using FEditByAIDetails = FProvenanceC2PA_EditByAIDetails;
}
