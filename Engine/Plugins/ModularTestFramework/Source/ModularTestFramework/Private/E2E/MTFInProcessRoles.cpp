// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFInProcessRoles.h"

#include "E2E/MTFE2ELog.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"

UWorld* UMTFServerRole_InProcess::GetHandlerWorld() const
{
	UGameInstance* GameInst = GameInstance.Get();
	return GameInst != nullptr ? GameInst->GetWorld() : nullptr;
}

bool UMTFServerRole_InProcess::IsReady() const
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr || !World->AreActorsInitialized())
	{
		return false;
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	const bool bDriverOk = NetDriver != nullptr
		? NetDriver->IsServer()
		: World->GetNetMode() == NM_Standalone;

	if (!bDriverOk)
	{
		return false;
	}

	// Remote (MultiProcess) roles do not gate on HasMatchStarted.
	AGameStateBase* GameState = World->GetGameState();
	return GameState != nullptr && GameState->HasMatchStarted();
}

UWorld* UMTFClientRole_InProcess::GetHandlerWorld() const
{
	UGameInstance* GameInst = GameInstance.Get();
	return GameInst != nullptr ? GameInst->GetWorld() : nullptr;
}

bool UMTFClientRole_InProcess::Connect(UMTFServerRole* /*Server*/)
{
	// PIE backend auto-connects clients via RunUnderOneProcess at RequestPlaySession; nothing
	// to do here. Returning success once the GameInstance is up keeps the role-lifecycle
	// contract consistent with cross-process backends that DO need a real Connect call.
	return GameInstance.IsValid();
}

bool UMTFClientRole_InProcess::Disconnect()
{
	// PIE backend topology is fixed by RequestPlaySession; tearing down the ServerConnection
	// from a test would leave the editor PIE session in a state EndPlayMap can't recover.
	// Tests requiring real disconnect/reconnect cycles must run on the MultiProcess backend.
	UE_LOGF(LogMTFE2EProc, Warning, "UMTFClientRole_InProcess::Disconnect: PIE backend cannot disconnect; use MultiProcess backend for reconnect tests");
	return true;
}

bool UMTFClientRole_InProcess::IsConnected() const
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return false;
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	if (NetDriver == nullptr || NetDriver->ServerConnection == nullptr)
	{
		return false;
	}
	if (NetDriver->ServerConnection->GetConnectionState() != USOCK_Open)
	{
		return false;
	}

	UGameInstance* GameInst = GameInstance.Get();
	if (GameInst == nullptr)
	{
		return false;
	}
	ULocalPlayer* LocalPlayer = GameInst->GetFirstGamePlayer();
	if (LocalPlayer == nullptr || LocalPlayer->PlayerController == nullptr)
	{
		return false;
	}

	// Replicated GameState arrives after server StartPlay. Remote (MultiProcess) roles do not gate on HasMatchStarted.
	AGameStateBase* GameState = World->GetGameState();
	return GameState != nullptr && GameState->HasMatchStarted();
}
