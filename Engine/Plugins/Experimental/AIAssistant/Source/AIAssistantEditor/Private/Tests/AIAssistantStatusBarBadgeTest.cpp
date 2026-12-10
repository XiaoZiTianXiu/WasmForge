// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AIAssistantStatusBarBadge.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	BEGIN_DEFINE_SPEC(
		FAIAssistantStatusBarBadgeSpec,
		"AIAssistant.Assistant.StatusBarBadge",
		AIAssistantTest::Flags)
	END_DEFINE_SPEC(FAIAssistantStatusBarBadgeSpec)

	void FAIAssistantStatusBarBadgeSpec::Define()
	{
		Describe(TEXT("FormatUnreadCount"), [this]() -> void
		{
			It(TEXT("shows counts from one to nine as digits"), [this]() -> void
			{
				for (int32 Count = 1; Count <= 9; ++Count)
				{
					TestEqual(
						FString::Printf(TEXT("Text for %d"), Count),
						FormatUnreadCount(Count).ToString(),
						FString::FromInt(Count));
				}
			});

			It(TEXT("shows nine plus for counts above nine"), [this]() -> void
			{
				TestEqual(TEXT("Text for 10"), FormatUnreadCount(10).ToString(), FString(TEXT("9+")));
				TestEqual(TEXT("Text for 250"), FormatUnreadCount(250).ToString(), FString(TEXT("9+")));
			});
		});

		Describe(TEXT("ResolveStatusBarBadgeState"), [this]() -> void
		{
			It(TEXT("shows nothing when no conversation is unread or waiting"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					0, 0, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestFalse(TEXT("Unread badge shown"), State.bShowUnreadCount);
				TestFalse(TEXT("Attention badge shown"), State.bShowAttention);
			});

			It(TEXT("shows the unread count when only unread conversations exist"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					3, 0, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestTrue(TEXT("Unread badge shown"), State.bShowUnreadCount);
				TestEqual(TEXT("Unread text"), State.UnreadCountText.ToString(), FString(TEXT("3")));
				TestFalse(TEXT("Attention badge shown"), State.bShowAttention);
			});

			It(TEXT("shows the attention badge instead of the count while a conversation is waiting"),
				[this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					3, 1, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestTrue(TEXT("Attention badge shown"), State.bShowAttention);
				TestFalse(TEXT("Unread badge shown"), State.bShowUnreadCount);
			});

			It(TEXT("returns to the unread count once nothing is waiting"), [this]() -> void
			{
				const FStatusBarBadgeState Waiting = ResolveStatusBarBadgeState(
					2, 1, EAttentionBadgeStyle::ReplacesUnreadCount);
				const FStatusBarBadgeState Answered = ResolveStatusBarBadgeState(
					2, 0, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestFalse(TEXT("Unread badge shown while waiting"), Waiting.bShowUnreadCount);
				TestTrue(TEXT("Unread badge shown once answered"), Answered.bShowUnreadCount);
				TestFalse(TEXT("Attention badge shown once answered"), Answered.bShowAttention);
			});

			It(TEXT("shows the attention badge on its own when nothing is unread"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					0, 2, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestTrue(TEXT("Attention badge shown"), State.bShowAttention);
				TestFalse(TEXT("Unread badge shown"), State.bShowUnreadCount);
			});

			It(TEXT("shows both badges when attention accompanies the unread count"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					4, 1, EAttentionBadgeStyle::AlongsideUnreadCount);
				TestTrue(TEXT("Attention badge shown"), State.bShowAttention);
				TestTrue(TEXT("Unread badge shown"), State.bShowUnreadCount);
				TestEqual(TEXT("Unread text"), State.UnreadCountText.ToString(), FString(TEXT("4")));
			});

			It(TEXT("shows only the attention badge alongside a count of zero"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					0, 1, EAttentionBadgeStyle::AlongsideUnreadCount);
				TestTrue(TEXT("Attention badge shown"), State.bShowAttention);
				TestFalse(TEXT("Unread badge shown"), State.bShowUnreadCount);
			});

			It(TEXT("writes a count above nine as nine plus"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					12, 0, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestEqual(TEXT("Unread text"), State.UnreadCountText.ToString(), FString(TEXT("9+")));
			});

			It(TEXT("writes a count of nine in full"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					9, 0, EAttentionBadgeStyle::ReplacesUnreadCount);
				TestEqual(TEXT("Unread text"), State.UnreadCountText.ToString(), FString(TEXT("9")));
			});

			It(TEXT("treats negative counts as zero"), [this]() -> void
			{
				const FStatusBarBadgeState State = ResolveStatusBarBadgeState(
					-1, -1, EAttentionBadgeStyle::AlongsideUnreadCount);
				TestFalse(TEXT("Unread badge shown"), State.bShowUnreadCount);
				TestFalse(TEXT("Attention badge shown"), State.bShowAttention);
			});
		});
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
