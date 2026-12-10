// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"

#include "AIAssistantToolAccessPreference.generated.h"

/**
 * The user's ceiling on unattended tool calls.
 *
 * The highest tool access mode allowed to run without asking first; anything above it
 * prompts.
 */
UENUM(BlueprintType)
enum class EAIAssistantToolAccessPreference : uint8
{
	/** Edits and runs code without asking when your request covers it. */
	Auto UMETA(DisplayName = "Auto"),
	/** Can take any action without asking. */
	Execute UMETA(DisplayName = "Full"),
	/** Asks before running code. */
	Write UMETA(DisplayName = "Edit"),
	/** Asks before editing or running code. */
	Read UMETA(DisplayName = "Read"),
	/** Asks before every action. */
	None UMETA(DisplayName = "Ask"),
};

namespace UE::AIAssistant
{
	#define UE_AI_ASSISTANT_TOOL_ACCESS_PREFERENCE_ENUM(X) \
		X(EAIAssistantToolAccessPreference::Auto, "auto"), \
		X(EAIAssistantToolAccessPreference::Execute, "execute"), \
		X(EAIAssistantToolAccessPreference::Write, "write"), \
		X(EAIAssistantToolAccessPreference::Read, "read"), \
		X(EAIAssistantToolAccessPreference::None, "none")

	AIASSISTANT_API void LexFromString(EAIAssistantToolAccessPreference& OutputValue, const TCHAR* String);
	AIASSISTANT_API FString LexToString(EAIAssistantToolAccessPreference Value);
}
