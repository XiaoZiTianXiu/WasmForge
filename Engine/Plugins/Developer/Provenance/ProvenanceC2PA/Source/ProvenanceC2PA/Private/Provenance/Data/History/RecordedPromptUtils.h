// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/PromptArgs.h"
#include "Provenance/Data/History/Actions/RecordedAction.h"

namespace UE::ProvenanceC2PA
{
/** The prompt an AI action recorded. @see RecordedPromptUtils::FindPrompt */
struct FRecordedPrompt
{
	FString Text;

	/** Marked sensitive when recording. The project settings may make it sensitive too. */
	bool bIsMarkedSensitive = false;
};
}

/** Writes and finds the prompts of a History's AI actions, so that every reader finds the same ones. */
namespace UE::ProvenanceC2PA::RecordedPromptUtils
{
/** Records InPrompt into the details of an AI action, or no prompt if it is unset. */
template<typename AIDetailsType>
void RecordPrompt(AIDetailsType& OutDetails, const TOptional<AssetProvenance::FPromptArgs>& InPrompt)
{
	OutDetails.PromptText = InPrompt ? InPrompt->Prompt.Text : FString();
	OutDetails.bPromptIsSensitive = InPrompt && InPrompt->Sensitivity == AssetProvenance::EProvenanceDataSensitivity::Sensitive;
}

/**
 * @return The prompt InAction recorded, or unset if it is not an AI action or its prompt is empty. An empty prompt is
 * no prompt: a prompt ingredient without text would say a prompt was used and then refuse to say what it was.
 */
TOptional<FRecordedPrompt> FindPrompt(const FRecordedAction& InAction);
}
