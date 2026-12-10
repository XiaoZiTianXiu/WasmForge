// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Misc/AutomationTest.h"
#include "Templates/UniquePtr.h"

#include "AIAssistantConversationNotifications.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	BEGIN_DEFINE_SPEC(
		FAIAssistantConversationNotificationsSpec,
		"AIAssistant.Assistant.ConversationNotifications",
		AIAssistantTest::Flags)

		TUniquePtr<FConversationNotifications> Notifications;

		// Notifications raised since BeforeEach, in order.
		TArray<ENotificationKind> RaisedNotifications;
	END_DEFINE_SPEC(FAIAssistantConversationNotificationsSpec)

	void FAIAssistantConversationNotificationsSpec::Define()
	{
		BeforeEach([this]() -> void
		{
			RaisedNotifications.Reset();
			Notifications = MakeUnique<FConversationNotifications>();
			Notifications->OnNotificationRaised.AddLambda(
				[this](ENotificationKind Kind) -> void
				{
					RaisedNotifications.Add(Kind);
				});
		});

		AfterEach([this]() -> void
		{
			Notifications.Reset();
		});

		Describe(TEXT("counts"), [this]() -> void
		{
			It(TEXT("start at zero"), [this]() -> void
			{
				TestEqual(TEXT("Unread"), Notifications->GetUnreadConversationCount(), 0);
				TestEqual(TEXT("Attention"), Notifications->GetAttentionConversationCount(), 0);
			});

			It(TEXT("hold what the frontend last reported"), [this]() -> void
			{
				Notifications->SetCounts(3, 1);
				TestEqual(TEXT("Unread"), Notifications->GetUnreadConversationCount(), 3);
				TestEqual(TEXT("Attention"), Notifications->GetAttentionConversationCount(), 1);

				Notifications->SetCounts(0, 2);
				TestEqual(TEXT("Unread"), Notifications->GetUnreadConversationCount(), 0);
				TestEqual(TEXT("Attention"), Notifications->GetAttentionConversationCount(), 2);
			});
		});

		Describe(TEXT("OnNotificationRaised"), [this]() -> void
		{
			It(TEXT("stays quiet for the first report, which only sets the baseline"),
				[this]() -> void
			{
				Notifications->SetCounts(2, 1);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 0);
			});

			It(TEXT("fires when the unread count rises"), [this]() -> void
			{
				Notifications->SetCounts(0, 0);
				Notifications->SetCounts(1, 0);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 1);
				TestTrue(
					TEXT("Kind"),
					RaisedNotifications.Num() == 1 &&
						RaisedNotifications[0] == ENotificationKind::Unread);
			});

			It(TEXT("fires when the attention count rises"), [this]() -> void
			{
				Notifications->SetCounts(0, 0);
				Notifications->SetCounts(0, 1);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 1);
				TestTrue(
					TEXT("Kind"),
					RaisedNotifications.Num() == 1 &&
						RaisedNotifications[0] == ENotificationKind::NeedsAttention);
			});

			It(TEXT("fires once for each count that rises"), [this]() -> void
			{
				Notifications->SetCounts(0, 0);
				Notifications->SetCounts(1, 1);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 2);
			});

			It(TEXT("stays quiet when a count falls or does not change"), [this]() -> void
			{
				Notifications->SetCounts(2, 1);
				Notifications->SetCounts(2, 1);
				Notifications->SetCounts(1, 0);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 0);
			});
		});

		Describe(TEXT("Reset"), [this]() -> void
		{
			It(TEXT("zeroes the counts"), [this]() -> void
			{
				Notifications->SetCounts(2, 1);
				Notifications->Reset();
				TestEqual(TEXT("Unread"), Notifications->GetUnreadConversationCount(), 0);
				TestEqual(TEXT("Attention"), Notifications->GetAttentionConversationCount(), 0);
			});

			It(TEXT("makes the next report a baseline instead of a notification"), [this]() -> void
			{
				Notifications->SetCounts(0, 0);
				Notifications->Reset();
				Notifications->SetCounts(3, 2);
				TestEqual(TEXT("Notifications raised"), RaisedNotifications.Num(), 0);

				Notifications->SetCounts(4, 2);
				TestEqual(TEXT("Notifications raised after a rise"), RaisedNotifications.Num(), 1);
			});
		});
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
