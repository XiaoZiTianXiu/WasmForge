// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassNavigationFragments.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassNavigationFragments)

const float FMassMoveTargetFragment::UnsetDistance = -1.f;

void FMassMoveTargetFragment::CreateNewAction(const EMassMovementAction InAction, const UWorld& InWorld)
{
	ensureMsgf(InWorld.GetNetMode() != NM_Client, TEXT("This version of SetDesiredAction should only be called on the authority."));
	CurrentAction = InAction;
	CurrentActionID++;
	CurrentActionWorldStartTime = InWorld.TimeSeconds;

	const AGameStateBase* GameState = InWorld.GetGameState();
	CurrentActionServerStartTime = GameState != nullptr ? GameState->GetServerWorldTimeSeconds() : CurrentActionWorldStartTime;

	MarkNetDirty();
}

void FMassMoveTargetFragment::CreateReplicatedAction(const EMassMovementAction InAction, const uint16 InActionID, const double InWorldStartTime, const double InServerStartTime)
{
	CurrentAction = InAction;
	CurrentActionID = InActionID;
	CurrentActionWorldStartTime = InWorldStartTime;
	CurrentActionServerStartTime = InServerStartTime;
}

FString FMassMoveTargetFragment::ToString() const
{
	return FString::Printf(TEXT("ActionID:%d Action:%s StartTime: World:%.1f Server:%.1f DesiredSpeed:%.1f "),
		CurrentActionID,
		*UEnum::GetValueAsString(CurrentAction),
		CurrentActionWorldStartTime,
		CurrentActionServerStartTime,
		DesiredSpeed.Get());
}
