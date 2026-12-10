// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantNotificationSettings.h"

#include "Sound/SoundBase.h"


UAIAssistantNotificationSettings::UAIAssistantNotificationSettings()
{
	NotificationSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(
		TEXT("/Engine/EditorSounds/Notifications/CompileSuccess_Cue.CompileSuccess_Cue")));
}

FName UAIAssistantNotificationSettings::GetContainerName() const
{
	return TEXT("Editor");
}

FName UAIAssistantNotificationSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

UE::AIAssistant::FNotificationPreferences UAIAssistantNotificationSettings::ToPreferences() const
{
	UE::AIAssistant::FNotificationPreferences Preferences;
	Preferences.bFlashTaskbar = bFlashTaskbar;
	Preferences.bShowTaskbarBadge = bShowTaskbarBadge;
	Preferences.bPlaySound = bPlaySound;
	Preferences.SoundAsset = NotificationSound.ToSoftObjectPath();
	Preferences.SoundCondition = bPlaySoundWhileEditorInForeground
		? UE::AIAssistant::ENotificationSoundCondition::WheneverNotified
		: UE::AIAssistant::ENotificationSoundCondition::WhenEditorInBackground;
	return Preferences;
}
