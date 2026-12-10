// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"

#include "AIAssistantSandboxMetaData.generated.h"

// The set of files modified by a single EDA conversation within a sandbox.
USTRUCT()
struct FAIAssistantConversationFiles
{
	GENERATED_BODY()

	// Absolute non-sandbox file paths modified by this conversation's agent.
	UPROPERTY()
	TArray<FString> Files;
};

// Custom metadata stored in FFileSandboxCore_SandboxMetaData::CustomData.
// Tracks which files were modified by each EDA conversation in this sandbox,
// enabling per-conversation accept/reject and attribution display.
USTRUCT()
struct FAIAssistantAgentWorkflowMetaData
{
	GENERATED_BODY()

	// Maps conversation string ID to the files that conversation's agent has
	// modified in this sandbox.
	UPROPERTY()
	TMap<FString, FAIAssistantConversationFiles> FilesByConversation;
};
