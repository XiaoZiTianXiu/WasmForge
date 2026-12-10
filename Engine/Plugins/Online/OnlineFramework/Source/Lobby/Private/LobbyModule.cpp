// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LobbyModule.h"

IMPLEMENT_MODULE(FLobbyModule, Lobby);

DEFINE_LOG_CATEGORY(LogLobby);

#if STATS
//DEFINE_STAT(STAT_LobbyStat1);
#endif

void FLobbyModule::StartupModule()
{	
}

void FLobbyModule::ShutdownModule()
{
}

