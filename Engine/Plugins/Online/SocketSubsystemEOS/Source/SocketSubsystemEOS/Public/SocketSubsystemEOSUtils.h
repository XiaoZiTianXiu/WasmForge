// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EOSShared.h"

#if WITH_EOS_P2P
#if defined(EOS_PLATFORM_BASE_FILE_NAME)
#include EOS_PLATFORM_BASE_FILE_NAME
#endif

#include "eos_common.h"
#endif

class ISocketSubsystemEOSUtils
{
public:
	virtual ~ISocketSubsystemEOSUtils() = default;

#if WITH_EOS_P2P
	virtual EOS_ProductUserId GetLocalUserId() = 0;
#endif
	virtual FString GetSessionId() = 0;

	virtual FName GetSubsystemInstanceName() = 0;

	virtual bool IsLoggedIn() = 0;
};
typedef TSharedPtr<ISocketSubsystemEOSUtils, ESPMode::ThreadSafe> ISocketSubsystemEOSUtilsPtr;
