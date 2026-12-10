// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IConcertBrowserItem.h"

#include "Widgets/Clients/Browser/Models/IClientNetworkStatisticsModel.h"

#include "INetworkMessagingExtension.h"

namespace UE::MultiUserServer
{
	void FConcertBrowserItemCommonImpl::SetDisplayMode(EConcertBrowserItemDisplayMode Value)
	{
		ItemDisplayMode = Value;
	}
	
	EConcertBrowserItemDisplayMode FConcertBrowserItemCommonImpl::GetDisplayMode() const
	{
		return ItemDisplayMode;
	}

	void FConcertBrowserItemCommonImpl::AppendSearchTerms(TArray<FString>& SearchTerms) const
	{
		SearchTerms.Add(GetDisplayName());
		const TOptional<FMessageTransportStatistics> Stats = GetLatestNetworkStatistics();
		SearchTerms.Add(NetworkStatistics::FormatIPv4AsString(Stats));
		
		if (Stats)
		{
			SearchTerms.Add(NetworkStatistics::FormatTotalBytesSent(*Stats));
			SearchTerms.Add(NetworkStatistics::FormatTotalBytesReceived(*Stats));
			SearchTerms.Add(NetworkStatistics::FormatAverageRTT(*Stats));
			SearchTerms.Add(NetworkStatistics::FormatBytesInflight(*Stats));
			SearchTerms.Add(NetworkStatistics::FormatTotalBytesLost(*Stats));
		}
	}
}
