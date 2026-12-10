// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"
#include "OnlineSubsystemGDKTypes.h"

class FOnlineSubsystemGDK;

/**
 * Async Task to set the current session for a user
 */
class FOnlineAsyncTaskGDKSetSessionActivity
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKSetSessionActivity(FOnlineSubsystemGDK* InGDKSubsystem,
										   FGDKContextHandle InGDKContext,										   
										   FGDKMultiplayerSessionHandle GDKSession);

	virtual ~FOnlineAsyncTaskGDKSetSessionActivity() = default;

	//~ Begin FOnlineAsyncItem Interface
	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKSetSessionActivity"); }

	virtual void Initialize() override;
	virtual void ProcessResults() override;

	virtual void TriggerDelegates() override;

protected:	
	FGDKMultiplayerSessionHandle GDKSession;
	FGDKContextHandle GDKContext;
};
