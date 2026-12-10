// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/OnlineReplStructs.h"
#include "OnlineBeaconReservation.generated.h"

/** A single player reservation */
USTRUCT()
struct FPlayerReservation
{
	GENERATED_USTRUCT_BODY()

		FPlayerReservation()
		: bAllowCrossplay(false)
		, ElapsedTime(0.0f)
	{}

	/** Unique id for this reservation */
	UPROPERTY(Transient)
		FUniqueNetIdRepl UniqueId;

	/** Info needed to validate user credentials when joining a server */
	UPROPERTY(Transient)
		FString ValidationStr;

	/** Platform this user is on */
	UPROPERTY(Transient)
		FString Platform;

	/** Does this player opt in to crossplay */
	UPROPERTY(Transient)
		bool bAllowCrossplay;

	/** Elapsed time since player made reservation and was last seen */
	UPROPERTY(Transient)
		float ElapsedTime;
};
