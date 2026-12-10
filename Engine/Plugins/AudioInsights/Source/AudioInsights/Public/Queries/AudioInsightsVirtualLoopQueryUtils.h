// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Queries/AudioInsightsQueryTypes.h"

#define UE_API AUDIOINSIGHTS_API

// Virtual loop query logic over plain data, shared by its provider and the tests.
namespace UE::Audio::Insights::Queries
{
	// Applies the virtual loop filter on top of MatchesFilter: PlayOrderIds is an exact match.
	UE_API bool MatchesVirtualLoopFilter(const FAudioInsightsVirtualLoopFilter& InFilter, const FString& InAssetPath, const FString& InDisplayName, const int64 InPlayOrderId);
} // namespace UE::Audio::Insights::Queries

#undef UE_API
