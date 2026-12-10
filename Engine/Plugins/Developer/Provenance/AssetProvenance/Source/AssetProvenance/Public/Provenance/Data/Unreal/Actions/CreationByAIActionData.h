// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/AIUsageDisclosure.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"

namespace UE::AssetProvenance
{
/**
 * Everything an Unreal manifest records about an asset a generative model produced.
 *
 * No source type: a generative creation states one thing and only one, that a model produced the whole asset.
 */
struct FCreationByAIActionData : FUnrealActionData
{
	/** What the user asked the model for, or unset if the creation recorded no prompt or the manifest withheld it. */
	TOptional<FPrompt> Prompt;

	/** Set instead of Prompt when a signed manifest withheld the prompt. Pass to ISensitiveDataRetriever::GetPrompt. */
	TOptional<Sensitivity::FSensitiveURL> SensitivePromptUrl;

	/** Which model, and how closely a person watched it, or unset if nothing was disclosed. */
	TOptional<FAIUsageDisclosure> Disclosure;

	/** What else the model was given - a reference image, a dataset, a seed. The prompt is not among them. */
	TArray<FUnrealIngredientData> Inputs;
};
}
