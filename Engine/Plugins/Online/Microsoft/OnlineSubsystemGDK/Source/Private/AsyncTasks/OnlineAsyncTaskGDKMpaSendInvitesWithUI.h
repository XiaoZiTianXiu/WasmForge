// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "OnlineAsyncTaskManagerGDK.h"

/**
 * Async task to send MPA invites by showing xbox UI to select invitees
 */
class FOnlineAsyncTaskGDKMpaSendInvitesWithUI
	: public FOnlineAsyncTaskGDK
{
public:
	FOnlineAsyncTaskGDKMpaSendInvitesWithUI(
		FOnlineSubsystemGDK* InGDKInterface,
		FGDKContextHandle InGDKContext,
		FGDKUserHandle InGDKUser
	);

	virtual FString ToString() const override { return TEXT("FOnlineAsyncTaskGDKMpaSendInvitesWithUI"); }

	virtual void Initialize() override;
	virtual void ProcessResults() override;

protected:
	FGDKContextHandle GDKContext;
	FGDKUserHandle GDKUser;
};
