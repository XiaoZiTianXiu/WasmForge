// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/AgentSkill.h"

#include "AgentSkillsTest.generated.h"

UCLASS(Hidden)
class UAgentSkillCustomPrompt : public UAgentSkill
{
	GENERATED_BODY()

protected:
	virtual FString GeneratePrompt_Implementation(const FString& InitialInstructions) const override
	{
		return InitialInstructions + FString(TEXT("BishBosh"));
	}
};

UCLASS(Hidden, Transient)
class UAgentSkillTransient : public UAgentSkill
{
	GENERATED_BODY()
};
