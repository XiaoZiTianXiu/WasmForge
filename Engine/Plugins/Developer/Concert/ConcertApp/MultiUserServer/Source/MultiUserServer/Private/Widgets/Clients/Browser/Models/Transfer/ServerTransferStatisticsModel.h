// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TransferStatisticsModel.h"

namespace UE::MultiUserServer
{
	class FServerTransferStatisticsModel : public FTransferStatisticsModelBase
	{
	public:

		FServerTransferStatisticsModel()
			:
			FTransferStatisticsModelBase(
			TClientTransferStatTracker<FOutboundTransferStatistics>::FShouldInclude::CreateLambda([](const auto&){ return true; }),
			TClientTransferStatTracker<FInboundTransferStatistics>::FShouldInclude::CreateLambda([](const auto& ){ return true; })
			)
		{}
	};
}

