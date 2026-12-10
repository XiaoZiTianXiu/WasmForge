// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantStatusBarBadge.h"

#include "Internationalization/Text.h"


#define LOCTEXT_NAMESPACE "AIAssistantStatusBarBadge"


namespace UE::AIAssistant
{
	namespace
	{
		// Largest count the badge writes out in full; anything above it reads "9+".
		constexpr int32 MaximumDisplayedUnreadCount = 9;
	}

	FText FormatUnreadCount(int32 UnreadCount)
	{
		if (UnreadCount > MaximumDisplayedUnreadCount)
		{
			return FText::Format(
				LOCTEXT("UnreadCountOverflow", "{0}+"), MaximumDisplayedUnreadCount);
		}
		return FText::AsNumber(UnreadCount);
	}

	FStatusBarBadgeState ResolveStatusBarBadgeState(
		int32 UnreadCount, int32 AttentionCount, EAttentionBadgeStyle Style)
	{
		FStatusBarBadgeState State;
		State.bShowAttention = AttentionCount > 0;
		const bool bAttentionHidesCount =
			State.bShowAttention && Style == EAttentionBadgeStyle::ReplacesUnreadCount;
		if (UnreadCount > 0 && !bAttentionHidesCount)
		{
			State.bShowUnreadCount = true;
			State.UnreadCountText = FormatUnreadCount(UnreadCount);
		}
		return State;
	}
}

#undef LOCTEXT_NAMESPACE
