// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/LyraTestControllerStartEliminationTest.h"

#include "GameModes/LyraExperienceDefinition.h"
#include "GameModes/LyraExperienceManagerComponent.h"
#include "System/LyraGameInstance.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(LyraTestControllerStartEliminationTest)

bool ULyraTestControllerStartEliminationTest::IsBootProcessComplete() const
{

	if (const UWorld* World = GetWorld(); World != nullptr && World->IsGameWorld())
	{
		AGameStateBase* GameState = World->GetGameState();
		if (GameState != nullptr)
		{
			ULyraExperienceManagerComponent* ExperienceComponent = GameState->FindComponentByClass<ULyraExperienceManagerComponent>();
			if (ExperienceComponent != nullptr && ExperienceComponent->IsExperienceLoaded())
			{
				return ExperienceComponent->GetCurrentExperienceChecked()->GetName().Contains("Elimination");
			}
		}
	}

	return false;
}
