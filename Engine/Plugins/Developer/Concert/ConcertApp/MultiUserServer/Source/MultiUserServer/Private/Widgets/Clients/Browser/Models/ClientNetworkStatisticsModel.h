// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IClientNetworkStatisticsModel.h"
#include "Misc/Optional.h"

namespace UE::MultiUserServer
{
	/** Synchronizes the network statistics (the statistics are updated async). */
	class FClientNetworkStatisticsModel : public IClientNetworkStatisticsModel
	{
	public:

		//~ Begin IClientNetworkStatisticsModel Interface
		virtual TOptional<FMessageTransportStatistics> GetLatestNetworkStatistics(const FMessageAddress& ClientAddress) const override;
		virtual bool IsOnline(const FMessageAddress& ClientAddress) const override;
		//~ End IClientNetworkStatisticsModel Interface
	};
}

