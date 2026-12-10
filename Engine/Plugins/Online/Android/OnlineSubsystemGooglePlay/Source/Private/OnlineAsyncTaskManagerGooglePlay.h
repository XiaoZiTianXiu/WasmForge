// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "OnlineAsyncTaskManager.h"
#include "OnlineSubsystemGooglePlayPackage.h"

/**
 *	Google Play version of the async task manager
 */
class FOnlineAsyncTaskManagerGooglePlay : public FOnlineAsyncTaskManager
{
public:

	FOnlineAsyncTaskManagerGooglePlay() {}

	// FOnlineAsyncTaskManager
	virtual void OnlineTick() override {}
};


