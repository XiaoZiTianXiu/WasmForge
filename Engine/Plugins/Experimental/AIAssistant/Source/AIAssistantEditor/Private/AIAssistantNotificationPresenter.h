// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "UObject/SoftObjectPath.h"

#include "AIAssistantConversationNotifications.h"


namespace UE::AIAssistant
{
	// When the notification sound plays.
	enum class ENotificationSoundCondition : uint8
	{
		// Only while the editor is not the foreground application.
		WhenEditorInBackground,
		// Whenever a notification is raised, which includes a collapsed assistant panel in the
		// foreground editor.
		WheneverNotified,
	};

	// What the user has asked to be told about, and how.
	struct FNotificationPreferences
	{
		// Flash the taskbar button when a notification arrives while the editor is in the
		// background.
		bool bFlashTaskbar = true;
		// Badge the taskbar button with the number of conversations that have a response the
		// user has not seen or are waiting on the user.
		bool bShowTaskbarBadge = true;
		// Play a sound when a notification is raised, subject to SoundCondition.
		bool bPlaySound = false;
		// The sound to play. Empty plays nothing.
		FSoftObjectPath SoundAsset;
		ENotificationSoundCondition SoundCondition = ENotificationSoundCondition::WhenEditorInBackground;
	};

	// The editor and operating system effects a notification can have. Implemented per
	// platform for the editor and by a fake in tests.
	class INotificationOutputs
	{
	public:
		virtual ~INotificationOutputs() = default;

		/** @return true iff the editor is the foreground application. */
		virtual bool IsEditorForeground() const = 0;

		/** Flash the editor's taskbar button until the editor is activated. */
		virtual void DrawAttentionToEditor() = 0;

		/**
		 * Badge the editor's taskbar icon with a number.
		 * @param Count The number to show. Zero removes the badge.
		 */
		virtual void SetTaskbarBadgeCount(int32 Count) = 0;

		/**
		 * Play a short editor sound.
		 * @param SoundAsset The sound asset to play.
		 */
		virtual void PlayNotificationSound(const FSoftObjectPath& SoundAsset) = 0;
	};

	// Turns conversation notifications into effects outside the editor's own UI: a flashing
	// taskbar button, a badge on the taskbar icon, and an optional sound. What counts as a
	// notification is decided by FConversationNotifications; this decides only how to show it.
	//
	// Must be created, ticked and destroyed on the game thread.
	class FNotificationPresenter
	{
	public:
		using FGetPreferences = TFunction<FNotificationPreferences()>;

		/**
		 * Construct a presenter and start listening for notifications.
		 *
		 * @param InNotifications The notifications to present. Must outlive the presenter.
		 * @param InOutputs Where effects are delivered.
		 * @param InGetPreferences Read each time a notification is raised or the badge is
		 *     refreshed, so a changed preference takes effect immediately.
		 */
		FNotificationPresenter(
			FConversationNotifications& InNotifications,
			TUniquePtr<INotificationOutputs> InOutputs,
			FGetPreferences InGetPreferences);

		~FNotificationPresenter();

		FNotificationPresenter(const FNotificationPresenter&) = delete;
		FNotificationPresenter& operator=(const FNotificationPresenter&) = delete;

		/**
		 * Refresh the taskbar badge from the current counts. The counts change when the user
		 * looks at a conversation, which raises no notification, so call this regularly.
		 */
		void Refresh();

	private:
		void OnNotificationRaised(ENotificationKind Kind);

		FConversationNotifications& Notifications;
		TUniquePtr<INotificationOutputs> Outputs;
		FGetPreferences GetPreferences;
		FDelegateHandle NotificationRaisedHandle;
		// Count last sent to the taskbar, so an unchanged badge is not redrawn.
		int32 LastTaskbarBadgeCount = 0;
	};
}
