// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RegularQueryService.h"

namespace UE::MultiUserClient::Replication
{
	FRegularQueryService::FRegularQueryService(const IConcertSyncClient& InOwningClient, float InInterval)
		: OwningClient(InOwningClient)
		, TickerDelegateHandle(FTSTicker::GetCoreTicker().AddTicker(
			TEXT("Multi-User Replication Query"),
			InInterval,
			[this](float)
			{
				Tick();
				return true;
			}))
		, StreamAndAuthorityQueryService(Token, OwningClient)
		, MuteStateQueryService(Token, OwningClient)
	{}

	FRegularQueryService::~FRegularQueryService()
	{
		FTSTicker::RemoveTicker(TickerDelegateHandle);
	}

	void FRegularQueryService::Tick()
	{
		StreamAndAuthorityQueryService.SendQueryEvent();
		MuteStateQueryService.SendQueryEvent();
	}
}
