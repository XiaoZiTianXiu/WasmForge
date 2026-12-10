// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

struct FMessageAddress;
struct FMessageTransportStatistics;

/** Synchronizes the network statistics (the statistics are updated async). */
namespace UE::LiveLinkHub::FClientNetworkStatisticsModel
{
	TOptional<FMessageTransportStatistics> GetLatestNetworkStatistics(const FMessageAddress& ClientAddress);
	bool IsOnline(const FMessageAddress& ClientAddress);
}
