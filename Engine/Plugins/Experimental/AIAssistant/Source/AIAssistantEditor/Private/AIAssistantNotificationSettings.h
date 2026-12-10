// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"

#include "AIAssistantNotificationPresenter.h"

#include "AIAssistantNotificationSettings.generated.h"

class USoundBase;

/**
 * Per-user preferences for how the Unreal Assistant tells the user that a conversation needs them
 * while the assistant panel is out of view or the editor is in the background.
 */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Assistant Notifications"))
class UAIAssistantNotificationSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAIAssistantNotificationSettings();

	//~ UDeveloperSettings interface
	virtual FName GetContainerName() const override;
	virtual FName GetCategoryName() const override;

	/** @return the settings as the notification presenter consumes them. */
	UE::AIAssistant::FNotificationPreferences ToPreferences() const;

	/**
	 * Flash the editor's taskbar button when a conversation finishes or needs you while the
	 * editor is in the background.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Taskbar")
	bool bFlashTaskbar = true;

	/**
	 * Badge the editor's taskbar icon with the number of conversations that have a response you
	 * have not seen or are waiting on you. Windows only.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Taskbar")
	bool bShowTaskbarBadge = true;

	/** Play a short sound when a conversation finishes or needs you. */
	UPROPERTY(EditAnywhere, config, Category = "Sound")
	bool bPlaySound = false;

	/** Sound to play. Plays through the editor, so the editor's own sound setting applies. */
	UPROPERTY(EditAnywhere, config, Category = "Sound", meta = (EditCondition = "bPlaySound"))
	TSoftObjectPtr<USoundBase> NotificationSound;

	/**
	 * Also play the sound while the editor is in the foreground and you cannot see the
	 * conversation, such as with the assistant panel collapsed. When off, it plays only while
	 * the editor is in the background.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Sound", meta = (EditCondition = "bPlaySound"))
	bool bPlaySoundWhileEditorInForeground = false;
};
