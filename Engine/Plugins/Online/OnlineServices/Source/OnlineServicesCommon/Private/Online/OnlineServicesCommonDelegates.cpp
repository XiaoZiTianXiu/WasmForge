// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Online/OnlineServicesCommonDelegates.h"
#include "Online/OnlineServicesCommon.h"

namespace UE::Online {

FOnOnlineAsyncOpCompletedParams::FOnOnlineAsyncOpCompletedParams(FOnlineServicesCommon& InOnlineServicesCommon, const TOptional<FOnlineError>& InOnlineError)
	: OnlineServicesCommon(StaticCastWeakPtr<FOnlineServicesCommon>(InOnlineServicesCommon.AsWeak()))
	, OnlineError(InOnlineError)
{
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FOnOnlineAsyncOpCompletedV2 OnOnlineAsyncOpCompletedV2;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

/* UE::Online */ }
