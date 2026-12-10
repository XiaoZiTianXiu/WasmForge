// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Logging/TokenizedMessage.h"
#include "StateTreePropertyBindings.h"
#include "StateTreeCompilerLogMessage.generated.h"

#define UE_API STATETREEEDITORMODULE_API

class UStateTreeState;

/** StateTree compiler log message */
USTRUCT(meta = (PythonType))
struct FStateTreeCompilerLogMessage
{
	GENERATED_BODY()

	FStateTreeCompilerLogMessage() = default;
	FStateTreeCompilerLogMessage(const EMessageSeverity::Type InSeverity, const UStateTreeState* InState, const FStateTreeBindableStructDesc& InItem, const FText& InMessage)
		: Severity(InSeverity)
		, State(InState)
		, Item(InItem)
		, Message(InMessage)
	{
	}

	/** Severity of the message. */
	UPROPERTY(meta = (PythonReadOnly))
	TEnumAsByte<EMessageSeverity::Type> Severity = EMessageSeverity::Error;

	/** (optional) The StateTree state the message refers to. */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<const UStateTreeState> State = nullptr;

	/** (optional) The StateTree item (condition/evaluator/task) the message refers to. */
	UPROPERTY(meta = (PythonReadOnly))
	FStateTreeBindableStructDesc Item;

	/** The message */
	UPROPERTY(meta = (PythonReadOnly))
	FText Message;
};

/** Formats a diagnostic with its state/item context; severity is supplied by the caller's logging channel. */
UE_API FString LexToString(const FStateTreeCompilerLogMessage& InMessage);

#undef UE_API
