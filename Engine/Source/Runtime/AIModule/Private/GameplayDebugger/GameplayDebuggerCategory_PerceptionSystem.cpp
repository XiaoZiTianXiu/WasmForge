// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayDebugger/GameplayDebuggerCategory_PerceptionSystem.h"

#if WITH_GAMEPLAY_DEBUGGER_MENU

#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionSystem.h"

FGameplayDebuggerCategory_PerceptionSystem::FGameplayDebuggerCategory_PerceptionSystem()
{
	bShowOnlyWithDebugActor = false;
}

TSharedRef<FGameplayDebuggerCategory> FGameplayDebuggerCategory_PerceptionSystem::MakeInstance()
{
	return MakeShareable(new FGameplayDebuggerCategory_PerceptionSystem());
}

void FGameplayDebuggerCategory_PerceptionSystem::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	UWorld* World = GetDataWorld(OwnerPC, DebugActor);
	check(World);

	const UAIPerceptionSystem* PerceptionSystem = UAIPerceptionSystem::GetCurrent(*World);
	if (PerceptionSystem != nullptr)
	{
		PerceptionSystem->DescribeSelfToGameplayDebugger(*this);
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER_MENU
