// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"
#include "OnlinePresenceInterfaceGDK.h"
#include "OnlineSubsystemGDKTypes.h"

class FOnlineSubsystemGDK;

/**
 * Async task to write achievements
 */
class FOnlineAsyncTaskGDKSetPresence
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKSetPresence(
		FOnlineSubsystemGDK* InGDKInterface,
		FGDKContextHandle InGDKContext,
		const FOnlineUserPresenceStatus& InPresenceStatus,
		const FString& InPresenceIdString,
		const FOnSetGDKPresenceCompleteDelegate& InTaskCompletionDelegate
);
	
	virtual ~FOnlineAsyncTaskGDKSetPresence() = default;

	//~ Begin FOnlineAsyncItem Interface
	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKSetPresence"); }

	// Starts in Game Thread
	virtual void Initialize() override;
	// Process in Online Thread
	virtual void ProcessResults() override;

	// Move results and trigger delegates in Game Thread
	virtual void TriggerDelegates() override;

protected:
	FGDKContextHandle GDKContext;
	const FOnSetGDKPresenceCompleteDelegate TaskCompletionDelegate;
	const FOnlineUserPresenceStatus PresenceStatus;
	const FString PresenceIdString;
};
