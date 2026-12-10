// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Queries/AudioInsightsEventQueryUtils.h"

#include "Queries/AudioInsightsQueryUtils.h"

namespace UE::Audio::Insights::Queries
{
	bool MatchesAudioEventFilter(const FAudioInsightsAudioEventFilter& InFilter, const FString& InEventName, const FString& InAssetPath, const FString& InDisplayName, const FString& InActorLabel, const int64 InPlayOrderId)
	{
		const bool bMatchesEventName   = InFilter.EventNames.IsEmpty()   || InFilter.EventNames.Contains(InEventName);
		const bool bMatchesActorLabel  = InFilter.ActorLabels.IsEmpty()  || InFilter.ActorLabels.Contains(InActorLabel);
		const bool bMatchesPlayOrderId = InFilter.PlayOrderIds.IsEmpty() || InFilter.PlayOrderIds.Contains(InPlayOrderId);

		return bMatchesEventName && bMatchesActorLabel && bMatchesPlayOrderId && MatchesFilter(InFilter, InAssetPath, InDisplayName);
	}
} // namespace UE::Audio::Insights::Queries
