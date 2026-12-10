// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskGDKSafeWriteSession.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSubsystemGDKTypes.h"

/** 
 * Async task used to have another local user Leave() a Live session.
 */
class FOnlineAsyncTaskGDKUnregisterLocalUser : public FOnlineAsyncTaskGDKSafeWriteSession
{
public:
	FOnlineAsyncTaskGDKUnregisterLocalUser(
		FOnlineSubsystemGDK* const InSubsystem,
		FGDKContextHandle InContext,
		const FName InSessionName,
		FGDKMultiplayerSessionHandle InGDKSession,
		const FUniqueNetIdGDKRef& InUserId,
		const FOnUnregisterLocalPlayerCompleteDelegate& InDelegate);

	// FOnlineAsyncItem
	virtual FString ToString() const override { return FString::Printf(TEXT("FOnlineAsyncTaskGDKUnregisterLocalUser %s"), *GetAsyncSafeWriteTaskInfoString()); }
	virtual void TriggerDelegates() override;

private:

	// FOnlineAsyncTaskGDKSafeWriteSession
	virtual bool UpdateSession(FGDKMultiplayerSessionHandle Session);

	FUniqueNetIdGDKRef UserId;
	FOnUnregisterLocalPlayerCompleteDelegate Delegate;
};
