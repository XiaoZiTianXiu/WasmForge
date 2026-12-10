// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewDebugCamera.h"

#include "Engine/DebugCameraController.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace UE::LiveDebugView
{

FScopedDebugCameraOwner::FScopedDebugCameraOwner(APlayerController* InController)
	: Controller(InController)
{
	if (Controller == nullptr || Controller->Player != nullptr)
	{
		return;
	}
	const UWorld* World = Controller->GetWorld();
	const UGameInstance* GameInstance = World != nullptr ? World->GetGameInstance() : nullptr;
	if (GameInstance == nullptr)
	{
		return;
	}

	for (ULocalPlayer* LocalPlayer : GameInstance->GetLocalPlayers())
	{
		const ADebugCameraController* DebugCamera = LocalPlayer != nullptr ? Cast<ADebugCameraController>(LocalPlayer->PlayerController) : nullptr;
		if (DebugCamera != nullptr && DebugCamera->OriginalControllerRef == Controller)
		{
			// Only the pointer: the player stays with the debug camera for input and viewing.
			Controller->Player = LocalPlayer;
			RestoredPlayer = LocalPlayer;
			return;
		}
	}
}

FScopedDebugCameraOwner::~FScopedDebugCameraOwner()
{
	// A command run in the scope may have turned the debug camera off, handing the player back to Controller for real.
	const bool bOwnsPlayerAgain = RestoredPlayer != nullptr && RestoredPlayer->PlayerController == Controller;
	if (RestoredPlayer != nullptr && Controller->Player == RestoredPlayer && !bOwnsPlayerAgain)
	{
		Controller->Player = nullptr;
	}
}

APlayerController* GetActiveLocalController(UWorld& World)
{
	if (GEngine != nullptr)
	{
		if (APlayerController* Active = GEngine->GetFirstLocalPlayerController(&World))
		{
			return Active;
		}
	}
	// Never a remote player's controller: on a server the first controller belongs to whoever connected first.
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PlayerController = It->Get(); PlayerController != nullptr && PlayerController->IsLocalController())
		{
			return PlayerController;
		}
	}
	return nullptr;
}

} // namespace UE::LiveDebugView
