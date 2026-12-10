// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/CheatManager.h"

#include "LiveDebugViewCheatExtension.generated.h"

/** Cheat for a client to ask its server for a Live Debug View replicator; runs only for players allowed cheats. */
UCLASS(MinimalAPI)
class ULiveDebugViewCheatExtension : public UCheatManagerExtension
{
	GENERATED_BODY()

public:
	/** Server: starts replicating results to this player and accepting their forwarded requests. */
	UFUNCTION(Exec)
	void LiveDebugViewConnect();

	/** Adds the extension to current and future cheat managers; idempotent, game thread only. */
	static void Register();

	/** Removes the extension from every cheat manager it was added to. */
	static void Unregister();
};
