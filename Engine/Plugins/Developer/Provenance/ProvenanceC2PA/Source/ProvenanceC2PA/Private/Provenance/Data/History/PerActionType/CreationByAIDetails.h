// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"
#include "UObject/ObjectMacros.h"

#include "CreationByAIDetails.generated.h"

/**
 * What a model creating the asset recorded beyond the common action data.
 *
 * No source type: a generative creation states one thing and only one, so it is a constant rather than a choice.
 *
 * This is the one action allowed to name its own inputs on itself. Section 18.15.4.5 sanctions the reference, nothing
 * else in a manifest can tie an input to the act that consumed it, and a manifest holds at most one created-or-opened
 * action - so there is no second chance to write it, which is why the inputs arrive with the call that starts the
 * history rather than being added to it afterwards.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_CreationByAIDetails
{
	GENERATED_BODY()

	/**
	 * What the user asked the model to do, and empty where they disclosed nothing.
	 *
	 * Empty rather than a companion flag, matching the public FPrompt's own rule that an empty prompt records nothing
	 * rather than recording emptiness.
	 */
	UPROPERTY()
	FString PromptText;

	/** Whether the caller marked the prompt sensitive when recording. Signing also treats it as sensitive if the settings or the analyzer say so. */
	UPROPERTY()
	bool bPromptIsSensitive = false;

	/** Indexes FManifestHistory::Disclosures, or INDEX_NONE where nothing was disclosed about the model. */
	UPROPERTY()
	int32 DisclosureIndex = INDEX_NONE;

	/** IDs of the ingredients fed to the model, indexing FManifestHistory::Ingredients by name. Excludes the prompt. */
	UPROPERTY()
	TArray<FString> InputIngredientIds;
};

namespace UE::ProvenanceC2PA
{
using FCreationByAIDetails = FProvenanceC2PA_CreationByAIDetails;
}
