// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeCompilerLogMessage.h"

#include "StateTreeState.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeCompilerLogMessage)

FString LexToString(const FStateTreeCompilerLogMessage& InMessage)
{
	FString Message;
	if (InMessage.State != nullptr)
	{
		Message += FString::Printf(TEXT("State '%s': "), *InMessage.State->Name.ToString());
	}

	if (InMessage.Item.ID.IsValid())
	{
		Message += FString::Printf(TEXT("%s '%s': "), *UEnum::GetDisplayValueAsText(InMessage.Item.DataSource).ToString(), *InMessage.Item.Name.ToString());
	}

	Message += InMessage.Message.ToString();
	return Message;
}
