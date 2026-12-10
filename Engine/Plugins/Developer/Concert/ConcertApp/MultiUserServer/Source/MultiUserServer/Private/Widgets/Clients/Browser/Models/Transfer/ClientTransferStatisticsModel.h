// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IMessageContext.h"
#include "TransferStatisticsModel.h"

namespace UE::MultiUserServer
{
	class FClientTransferStatisticsModel : public FTransferStatisticsModelBase
	{
	public:
		
		FClientTransferStatisticsModel(const FMessageAddress& ClientAddress);

	protected:
		
		static bool ShouldIncludeOutboundStat(const FOutboundTransferStatistics& Item, const FMessageAddress ClientAddress);
		static bool ShouldIncludeInboundStat(const FInboundTransferStatistics& Item, const FMessageAddress ClientAddress);
	};
}

