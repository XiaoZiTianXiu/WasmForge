// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/History/RecordedPromptUtils.h"

#include "Provenance/Data/History/PerActionType/CreationByAIDetails.h"
#include "Provenance/Data/History/PerActionType/EditByAIDetails.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::ProvenanceC2PA::RecordedPromptUtilsDetail
{
template<typename AIDetailsType>
static TOptional<FRecordedPrompt> ToRecordedPrompt(const AIDetailsType& InDetails)
{
	if (InDetails.PromptText.IsEmpty())
	{
		return {};
	}

	return FRecordedPrompt{ .Text = InDetails.PromptText, .bIsMarkedSensitive = InDetails.bPromptIsSensitive };
}
}

namespace UE::ProvenanceC2PA::RecordedPromptUtils
{
TOptional<FRecordedPrompt> FindPrompt(const FRecordedAction& InAction)
{
	using namespace RecordedPromptUtilsDetail;

	if (const FCreationByAIDetails* const Creation = InAction.Details.GetPtr<FCreationByAIDetails>())
	{
		return ToRecordedPrompt(*Creation);
	}

	if (const FEditByAIDetails* const Edit = InAction.Details.GetPtr<FEditByAIDetails>())
	{
		return ToRecordedPrompt(*Edit);
	}

	return {};
}
}
