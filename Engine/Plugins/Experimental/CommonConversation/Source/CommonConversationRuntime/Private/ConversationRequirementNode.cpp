// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConversationRequirementNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConversationRequirementNode)

EConversationRequirementResult MergeRequirements(EConversationRequirementResult CurrentResult, EConversationRequirementResult MergeResult)
{
	if ((int64)MergeResult > (int64)CurrentResult)
	{
		return MergeResult;
	}

	return CurrentResult;
}

EConversationRequirementResult UConversationRequirementNode::IsRequirementSatisfied_Implementation(const FConversationContext& Context) const
{
	return EConversationRequirementResult::FailedAndHidden;
}

