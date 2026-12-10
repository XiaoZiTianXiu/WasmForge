// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VPGameMode.h"

#include "Actors/VPRootActor.h"

#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"

AActor* AVPGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	RootActor = nullptr;

	AWorldSettings* WorldSetting = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr;
	if (WorldSetting)
	{
		UVPWorldAssetUserData* UserData = CastChecked<UVPWorldAssetUserData>(WorldSetting->GetAssetUserDataOfClass(UVPWorldAssetUserData::StaticClass()), ECastCheckedType::NullAllowed);
		if (UserData)
		{
			RootActor = UserData->LastSelectedRootActorRef.Get();
		}
	}

	if (RootActor == nullptr)
	{
		if (TActorIterator<AVPRootActor> It(GetWorld()); It)
		{
			RootActor = *It;
		}
	}

	AActor* Result = RootActor;
	if (Result == nullptr)
	{
		Result = Super::ChoosePlayerStart_Implementation(Player);
	}

	return Result;
}
