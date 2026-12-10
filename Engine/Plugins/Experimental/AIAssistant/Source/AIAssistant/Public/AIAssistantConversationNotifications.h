// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Delegates/DelegateCombinations.h"


namespace UE::AIAssistant
{
	/** Why a conversation is asking for the user's attention. */
	enum class ENotificationKind : uint8
	{
		/** The agent finished a response the user has not seen. */
		Unread,
		/** The conversation is blocked until the user answers, e.g. a tool permission request. */
		NeedsAttention,
	};

	/**
	 * Holds the numbers of conversations the user should go and look at, as the frontend reports
	 * them, so UI such as the "Ask AI" status bar button can show how many there are while the
	 * panel is out of view.
	 *
	 * The frontend decides what counts: a conversation is unread when a response finished while
	 * the user could not see it (the host says whether the editor is the active application with
	 * FWebApi::SetHostActive, and the frontend adds whether its own page is visible), and needs
	 * attention when it is blocked on the user.
	 *
	 * All methods must be called on the game thread.
	 */
	class FConversationNotifications
	{
	public:
		AIASSISTANT_API FConversationNotifications();
		AIASSISTANT_API ~FConversationNotifications();

		/**
		 * Broadcast when a count rises: a response finished, or a conversation started waiting
		 * on the user, out of the user's sight.
		 */
		DECLARE_MULTICAST_DELEGATE_OneParam(FOnNotificationRaised, ENotificationKind);
		FOnNotificationRaised OnNotificationRaised;

		/**
		 * Record the counts the frontend reports. Raises a notification for each count that
		 * rose, except for the first report after construction or Reset(), which only sets the
		 * baseline.
		 *
		 * @param InUnreadCount Conversations with a response the user has not seen.
		 * @param InAttentionCount Conversations waiting on the user that the user cannot see.
		 */
		AIASSISTANT_API void SetCounts(int32 InUnreadCount, int32 InAttentionCount);

		/**
		 * Forget the reported counts, e.g. when the frontend's page is replaced. The next report
		 * sets the baseline.
		 */
		AIASSISTANT_API void Reset();

		/** @return the number of conversations with a response the user has not seen. */
		AIASSISTANT_API int32 GetUnreadConversationCount() const;

		/** @return the number of conversations waiting on the user that the user cannot see. */
		AIASSISTANT_API int32 GetAttentionConversationCount() const;

	private:
		int32 UnreadCount = 0;
		int32 AttentionCount = 0;
		// Whether a report has arrived since construction or the last Reset().
		bool bHasBaseline = false;
	};
}
