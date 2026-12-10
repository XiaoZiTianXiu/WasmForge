// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Sound/SoundBase.h"
#include "UObject/SoftObjectPath.h"
#include "Templates/UniquePtr.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#include "AIAssistantConversationNotifications.h"
#include "AIAssistantNotificationPresenter.h"
#include "AIAssistantNotificationSettings.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AIAssistant
{
	// What the presenter asked of its outputs, and the foreground state they report. Owned by
	// the spec so it outlives the presenter, which owns the outputs.
	struct FRecordedEffects
	{
		bool bForeground = true;
		int32 DrawAttentionCount = 0;
		TArray<int32> TaskbarBadgeCounts;
		TArray<FSoftObjectPath> PlayedSounds;

		int32 LatestTaskbarBadgeCount() const
		{
			return TaskbarBadgeCounts.IsEmpty() ? -1 : TaskbarBadgeCounts.Last();
		}
	};

	namespace
	{
		class FFakeNotificationOutputs : public INotificationOutputs
		{
		public:
			explicit FFakeNotificationOutputs(FRecordedEffects& InEffects) : Effects(InEffects)
			{
			}

			virtual bool IsEditorForeground() const override
			{
				return Effects.bForeground;
			}

			virtual void DrawAttentionToEditor() override
			{
				++Effects.DrawAttentionCount;
			}

			virtual void SetTaskbarBadgeCount(int32 Count) override
			{
				Effects.TaskbarBadgeCounts.Add(Count);
			}

			virtual void PlayNotificationSound(const FSoftObjectPath& SoundAsset) override
			{
				Effects.PlayedSounds.Add(SoundAsset);
			}

		private:
			FRecordedEffects& Effects;
		};
	}

	BEGIN_DEFINE_SPEC(
		FAIAssistantNotificationPresenterSpec,
		"AIAssistant.Assistant.NotificationPresenter",
		AIAssistantTest::Flags)

		TUniquePtr<FConversationNotifications> Notifications;
		FNotificationPreferences Preferences;
		FRecordedEffects Effects;
		TUniquePtr<FNotificationPresenter> Presenter;

		// What the frontend has reported so far, one conversation at a time.
		int32 UnreadCount = 0;
		int32 AttentionCount = 0;

		void CompleteConversation(const FString& ConversationIdString)
		{
			++UnreadCount;
			Notifications->SetCounts(UnreadCount, AttentionCount);
		}

		void SetNeedsAttention(const FString& ConversationIdString, bool bNeedsAttention)
		{
			AttentionCount += bNeedsAttention ? 1 : -1;
			Notifications->SetCounts(UnreadCount, AttentionCount);
		}

		void ClearUnread()
		{
			UnreadCount = 0;
			Notifications->SetCounts(UnreadCount, AttentionCount);
		}
	END_DEFINE_SPEC(FAIAssistantNotificationPresenterSpec)

	void FAIAssistantNotificationPresenterSpec::Define()
	{
		BeforeEach([this]() -> void
		{
			Preferences = FNotificationPreferences();
			Effects = FRecordedEffects();
			UnreadCount = 0;
			AttentionCount = 0;
			Notifications = MakeUnique<FConversationNotifications>();
			// The first report only sets the baseline, so notifications start from nothing.
			Notifications->SetCounts(0, 0);
			Presenter = MakeUnique<FNotificationPresenter>(
				*Notifications,
				MakeUnique<FFakeNotificationOutputs>(Effects),
				[this]() -> FNotificationPreferences
				{
					return Preferences;
				});
		});

		AfterEach([this]() -> void
		{
			Presenter.Reset();
			Notifications.Reset();
		});

		Describe(TEXT("taskbar flash"), [this]() -> void
		{
			It(TEXT("flashes the taskbar when a response finishes while the editor is in the background"),
				[this]() -> void
			{
				Effects.bForeground = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Flashes"), Effects.DrawAttentionCount, 1);
			});

			It(TEXT("flashes the taskbar when a conversation needs attention in a background editor"),
				[this]() -> void
			{
				Effects.bForeground = false;
				SetNeedsAttention(TEXT("conversation-a"), true);
				TestEqual(TEXT("Flashes"), Effects.DrawAttentionCount, 1);
			});

			It(TEXT("does not flash the taskbar while the editor is in the foreground"),
				[this]() -> void
			{
				Effects.bForeground = true;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Flashes"), Effects.DrawAttentionCount, 0);
			});

			It(TEXT("does not flash the taskbar when the preference is off"), [this]() -> void
			{
				Preferences.bFlashTaskbar = false;
				Effects.bForeground = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Flashes"), Effects.DrawAttentionCount, 0);
			});
		});

		Describe(TEXT("taskbar badge"), [this]() -> void
		{
			It(TEXT("badges the taskbar icon with the unread count"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				CompleteConversation(TEXT("conversation-b"));
				TestEqual(TEXT("Latest badge"), Effects.LatestTaskbarBadgeCount(), 2);
			});

			It(TEXT("counts a conversation that needs attention like an unread one"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				SetNeedsAttention(TEXT("conversation-b"), true);
				TestEqual(TEXT("Latest badge"), Effects.LatestTaskbarBadgeCount(), 2);
			});

			It(TEXT("badges the taskbar icon for a conversation that only needs attention"),
				[this]() -> void
			{
				SetNeedsAttention(TEXT("conversation-a"), true);
				TestEqual(TEXT("Latest badge"), Effects.LatestTaskbarBadgeCount(), 1);
			});

			It(TEXT("removes the badge once nothing is unread or waiting"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				ClearUnread();
				Presenter->Refresh();
				TestEqual(TEXT("Latest badge"), Effects.LatestTaskbarBadgeCount(), 0);
			});

			It(TEXT("does not redraw an unchanged badge"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				const int32 BadgeUpdateCount = Effects.TaskbarBadgeCounts.Num();
				Presenter->Refresh();
				Presenter->Refresh();
				TestEqual(TEXT("Badge updates"), Effects.TaskbarBadgeCounts.Num(), BadgeUpdateCount);
			});

			It(TEXT("removes the badge when the preference is switched off"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				Preferences.bShowTaskbarBadge = false;
				Presenter->Refresh();
				TestEqual(TEXT("Latest badge"), Effects.LatestTaskbarBadgeCount(), 0);
			});

			It(TEXT("leaves the taskbar icon alone when the preference is off"), [this]() -> void
			{
				Preferences.bShowTaskbarBadge = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Badge updates"), Effects.TaskbarBadgeCounts.Num(), 0);
			});

			It(TEXT("removes the badge when the presenter is destroyed"), [this]() -> void
			{
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Badge while presenting"), Effects.LatestTaskbarBadgeCount(), 1);

				Presenter.Reset();
				TestEqual(TEXT("Badge after destruction"), Effects.LatestTaskbarBadgeCount(), 0);
			});
		});

		Describe(TEXT("sound"), [this]() -> void
		{
			It(TEXT("does not play a sound by default"), [this]() -> void
			{
				Preferences.SoundAsset = FSoftObjectPath(TEXT("/Game/Sounds/Chime.Chime"));
				Effects.bForeground = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Sounds played"), Effects.PlayedSounds.Num(), 0);
			});

			It(TEXT("plays the configured sound when the editor is in the background"), [this]() -> void
			{
				Preferences.bPlaySound = true;
				Preferences.SoundAsset = FSoftObjectPath(TEXT("/Game/Sounds/Chime.Chime"));
				Effects.bForeground = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Sounds played"), Effects.PlayedSounds.Num(), 1);
				TestEqual(
					TEXT("Sound asset"),
					Effects.PlayedSounds.IsEmpty() ? FString() : Effects.PlayedSounds[0].ToString(),
					FString(TEXT("/Game/Sounds/Chime.Chime")));
			});

			It(TEXT("stays silent in the foreground when it is limited to the background"),
				[this]() -> void
			{
				Preferences.bPlaySound = true;
				Preferences.SoundAsset = FSoftObjectPath(TEXT("/Game/Sounds/Chime.Chime"));
				Preferences.SoundCondition = ENotificationSoundCondition::WhenEditorInBackground;
				Effects.bForeground = true;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Sounds played"), Effects.PlayedSounds.Num(), 0);
			});

			It(TEXT("plays in the foreground when it is allowed whenever notified"), [this]() -> void
			{
				Preferences.bPlaySound = true;
				Preferences.SoundAsset = FSoftObjectPath(TEXT("/Game/Sounds/Chime.Chime"));
				Preferences.SoundCondition = ENotificationSoundCondition::WheneverNotified;
				Effects.bForeground = true;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Sounds played"), Effects.PlayedSounds.Num(), 1);
			});

			It(TEXT("stays silent without a sound asset"), [this]() -> void
			{
				Preferences.bPlaySound = true;
				Preferences.SoundAsset.Reset();
				Effects.bForeground = false;
				CompleteConversation(TEXT("conversation-a"));
				TestEqual(TEXT("Sounds played"), Effects.PlayedSounds.Num(), 0);
			});
		});

		Describe(TEXT("settings"), [this]() -> void
		{
			It(TEXT("limits the sound to the background editor unless foreground play is on"),
				[this]() -> void
			{
				UAIAssistantNotificationSettings* Settings =
					NewObject<UAIAssistantNotificationSettings>(GetTransientPackage());
				Settings->bPlaySoundWhileEditorInForeground = false;
				TestTrue(
					TEXT("Sound condition"),
					Settings->ToPreferences().SoundCondition ==
						ENotificationSoundCondition::WhenEditorInBackground);
			});

			It(TEXT("allows the sound in the foreground editor when asked"), [this]() -> void
			{
				UAIAssistantNotificationSettings* Settings =
					NewObject<UAIAssistantNotificationSettings>(GetTransientPackage());
				Settings->bPlaySoundWhileEditorInForeground = true;
				TestTrue(
					TEXT("Sound condition"),
					Settings->ToPreferences().SoundCondition ==
						ENotificationSoundCondition::WheneverNotified);
			});

			It(TEXT("carries the other settings across unchanged"), [this]() -> void
			{
				UAIAssistantNotificationSettings* Settings =
					NewObject<UAIAssistantNotificationSettings>(GetTransientPackage());
				Settings->bFlashTaskbar = false;
				Settings->bShowTaskbarBadge = false;
				Settings->bPlaySound = true;
				Settings->NotificationSound = TSoftObjectPtr<USoundBase>(
					FSoftObjectPath(TEXT("/Game/Sounds/Chime.Chime")));

				const FNotificationPreferences Converted = Settings->ToPreferences();
				TestFalse(TEXT("Flash"), Converted.bFlashTaskbar);
				TestFalse(TEXT("Badge"), Converted.bShowTaskbarBadge);
				TestTrue(TEXT("Play sound"), Converted.bPlaySound);
				TestEqual(
					TEXT("Sound asset"), Converted.SoundAsset.ToString(),
					FString(TEXT("/Game/Sounds/Chime.Chime")));
			});
		});
	}
}

#endif  // WITH_DEV_AUTOMATION_TESTS
