// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantNotificationPresenter.h"

#include "Math/UnrealMathUtility.h"


namespace UE::AIAssistant
{
	namespace
	{
		// A conversation waiting on the user counts the same as one with an unseen response.
		int32 CountConversationsNeedingUser(const FConversationNotifications& Notifications)
		{
			return FMath::Max(0, Notifications.GetUnreadConversationCount()) +
				FMath::Max(0, Notifications.GetAttentionConversationCount());
		}
	}

	FNotificationPresenter::FNotificationPresenter(
		FConversationNotifications& InNotifications,
		TUniquePtr<INotificationOutputs> InOutputs,
		FGetPreferences InGetPreferences) :
		Notifications(InNotifications),
		Outputs(MoveTemp(InOutputs)),
		GetPreferences(MoveTemp(InGetPreferences))
	{
		check(Outputs.IsValid());
		check(GetPreferences);
		NotificationRaisedHandle = Notifications.OnNotificationRaised.AddRaw(
			this, &FNotificationPresenter::OnNotificationRaised);
	}

	FNotificationPresenter::~FNotificationPresenter()
	{
		Notifications.OnNotificationRaised.Remove(NotificationRaisedHandle);
		if (LastTaskbarBadgeCount != 0)
		{
			Outputs->SetTaskbarBadgeCount(0);
		}
	}

	void FNotificationPresenter::Refresh()
	{
		int32 BadgeCount = 0;
		if (GetPreferences().bShowTaskbarBadge)
		{
			BadgeCount = CountConversationsNeedingUser(Notifications);
		}
		if (BadgeCount != LastTaskbarBadgeCount)
		{
			LastTaskbarBadgeCount = BadgeCount;
			Outputs->SetTaskbarBadgeCount(BadgeCount);
		}
	}

	void FNotificationPresenter::OnNotificationRaised(ENotificationKind Kind)
	{
		const FNotificationPreferences Preferences = GetPreferences();
		const bool bEditorInBackground = !Outputs->IsEditorForeground();

		if (bEditorInBackground && Preferences.bFlashTaskbar)
		{
			Outputs->DrawAttentionToEditor();
		}

		const bool bSoundWanted =
			Preferences.bPlaySound && !Preferences.SoundAsset.IsNull() &&
			(bEditorInBackground ||
				Preferences.SoundCondition == ENotificationSoundCondition::WheneverNotified);
		if (bSoundWanted)
		{
			Outputs->PlayNotificationSound(Preferences.SoundAsset);
		}

		// The badge changes with the count this notification just raised, so show it now
		// rather than at the next refresh.
		Refresh();
	}
}
