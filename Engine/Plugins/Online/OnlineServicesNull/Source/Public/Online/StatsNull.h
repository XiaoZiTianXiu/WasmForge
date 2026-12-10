// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Online/StatsCommon.h"

#define UE_API ONLINESERVICESNULL_API

namespace UE::Online {

class FOnlineServicesNull;

class FStatsNull : public FStatsCommon
{
public:
	using Super = FStatsCommon;

	UE_API FStatsNull(FOnlineServicesNull& InOwningSubsystem);
};

/* UE::Online */ }

#undef UE_API
