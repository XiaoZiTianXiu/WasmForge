// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"
#include "OnlineExternalUIInterfaceGDK.h"
#include "OnlineSubsystemGDKTypes.h"

class FOnlineSubsystemGDK;

/**
 * Async task to write achievements
 */
class FOnlineAsyncTaskGDKShowLoginUI
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKShowLoginUI(
		FOnlineSubsystemGDK* InGDKInterface,
		bool bAllowGuestLogin,
		const FOnQueryGDKShowLoginUICompleteDelegate& InTaskCompletionDelegate);

	virtual ~FOnlineAsyncTaskGDKShowLoginUI() = default;

	//~ Begin FOnlineAsyncItem Interface
	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKShowLoginUI"); }

	// Starts in Game Thread
	virtual void Initialize() override;

	// Move results and trigger delegates in Game Thread
	virtual void TriggerDelegates() override;

protected:
	const FOnQueryGDKShowLoginUICompleteDelegate TaskCompletionDelegate;
	FGDKUserHandle NewUser;
	HRESULT hResult;
	bool bAllowGuestLogin;
};
